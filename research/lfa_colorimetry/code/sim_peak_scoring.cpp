// ============================================================================
// Monte Carlo Study: Unified Warrick + Beta Peak Scoring (Positives & Negatives)
//
// Runs the EXACT production fia::computers::LfaComputer pipeline (pure Warrick
// chord-window scanning across [3.5, 11.0] mm with Control-derived adaptive
// shoulder width `w_auc` and skewed Beta positional penalty `W_Beta(d)`) on
// realistic noisy synthetic LFA strips for:
//   Study A: True Negatives (T = 0) — Single-Frame (N=200) & 9-Frame Rolling (N=60)
//   Study B: Positives across Amplitude (1..25 DN) x Position (-4.2..-8.0 mm)
//            x Beta width sigma (0.6, 1.0, 1.5, 2.5 mm) — Single-Frame & 9-Frame
//
// Build (from repo root after `make test`):
//   clang++ -std=c++17 -O3 -Wall -Wextra -Wpedantic -Werror -pthread \
//     -Itools/include -Icomputers/lfa/include -Itests/corpus \
//     build/obj/tools/*.o build/obj/computers/lfa/lfa_computer.o \
//     build/obj/corpus/synthetic_lfa.o \
//     research/lfa_colorimetry/code/sim_peak_scoring.cpp -o /tmp/sim_peak_scoring
// ============================================================================

#include "fia/computers/lfa_computer.hpp"
#include "synthetic_lfa.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <mutex>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

namespace {

// Minimal JSON field extractor matching tests/computers/test_lfa_computer.cpp
double extractJsonNum(const std::string& json, const std::string& key, size_t start_pos = 0) {
    const std::string needle = "\"" + key + "\":";
    const size_t pos = json.find(needle, start_pos);
    if (pos == std::string::npos) return std::nan("");
    const char* p = json.c_str() + pos + needle.size();
    char* endp = nullptr;
    const double val = std::strtod(p, &endp);
    if (endp == p) return std::nan("");
    return val;
}

bool extractJsonBool(const std::string& json, const std::string& key, size_t start_pos = 0) {
    const std::string needle = "\"" + key + "\":";
    const size_t pos = json.find(needle, start_pos);
    if (pos == std::string::npos) return false;
    return json.compare(pos + needle.size(), 4, "true") == 0;
}

struct LineReadout {
    bool ok = false;
    double bg_mad = 0.0;
    double ctrl_sig = 0.0;
    double w_auc_mm = 0.0;
    bool edges_valid = false;
    double peak_x_mm = -5.0;
    double signal = 0.0;
    double auc = 0.0;
    double snr = 0.0;
};

LineReadout parseReadout(const fia::ResultPacket& pkt) {
    LineReadout r;
    r.ok = pkt.status.ok;
    if (!r.ok) return r;
    const auto& j = pkt.data_json;
    r.bg_mad = extractJsonNum(j, "bg_noise_mad");
    r.w_auc_mm = extractJsonNum(j, "peak_window_mm");
    const size_t cpos = j.find("\"control\"");
    if (cpos != std::string::npos) {
        r.ctrl_sig = extractJsonNum(j, "signal", cpos);
    }
    const size_t tpos = j.find("\"T_A\"");
    if (tpos != std::string::npos) {
        r.edges_valid = extractJsonBool(j, "edges_valid", tpos);
        r.peak_x_mm = extractJsonNum(j, "peak_x_mm", tpos);
        r.signal = extractJsonNum(j, "signal", tpos);
        r.auc = extractJsonNum(j, "auc", tpos);
        r.snr = extractJsonNum(j, "snr", tpos);
    }
    return r;
}

std::string makeConfigJson(double sigma_mm, int rolling_frames) {
    std::ostringstream oss;
    oss << std::fixed << std::setprecision(3)
        << "{\"guide_orientation\":\"landscape\""
        << ",\"local_bg_mode\":\"warrick\""
        << ",\"compute_auc\":true"
        << ",\"include_vectors\":false"
        << ",\"test_use_beta\":true"
        << ",\"test_min_dist_mm\":3.5"
        << ",\"test_beta_mode_t\":0.2"
        << ",\"test_search_sigma_mm\":" << sigma_mm
        << ",\"test_lines\":[{\"id\":\"T_A\",\"offset_mm\":-5.0}]"
        << ",\"median_window\":1"
        << ",\"suppression_factor\":1.0"
        << ",\"min_peak_mad_mult\":0.0"
        << ",\"min_peak_abs_floor\":0.0"
        << ",\"rolling_frames\":" << rolling_frames
        << ",\"rolling_outlier_confidence\":" << (rolling_frames > 1 ? 0.99 : 0.0)
        << "}";
    return oss.str();
}

fia::corpus::LfaPhantomSpec makeBaseSpec() {
    fia::corpus::LfaPhantomSpec spec;
    spec.canvas_width = 720;
    spec.canvas_height = 440;
    spec.strip_length_mm = 24.0f;
    spec.strip_width_mm = 4.5f;
    spec.px_per_mm = 22.0f;
    // Place Control at +6.0 mm from strip center so Test window [-3.5, -11.0] mm
    // sits well inside the nitrocellulose membrane with generous left margin!
    spec.control_offset_from_center_mm = 6.0f;
    spec.membrane_shading = 5.0f;
    return spec;
}

// Deterministic realistic hand-held smartphone frame spec (ISO 400-800 indoor CMOS noise)
fia::corpus::TrajectoryFrameSpec makeFrameSpec(int frame_idx, int burst_idx, bool jitter) {
    fia::corpus::TrajectoryFrameSpec tf;
    tf.frame_index = static_cast<uint64_t>(frame_idx);
    tf.timestamp_ms = static_cast<double>(frame_idx) * 33.333;
    // Slight deterministic hand drift/tremor & lighting variation
    const double ph = 0.73 * static_cast<double>(frame_idx) + 1.91 * static_cast<double>(burst_idx);
    if (jitter) {
        tf.tx_px = static_cast<float>(6.0 * std::sin(ph) + 2.5 * std::cos(2.3 * ph));
        tf.ty_px = static_cast<float>(4.5 * std::cos(0.9 * ph) + 1.8 * std::sin(2.7 * ph));
        tf.angle_deg = static_cast<float>(1.2 * std::sin(0.6 * ph));
        tf.scale = static_cast<float>(1.0 + 0.012 * std::cos(0.8 * ph));
    } else {
        tf.tx_px = static_cast<float>(4.0 * std::sin(ph));
        tf.ty_px = static_cast<float>(3.0 * std::cos(ph));
        tf.angle_deg = static_cast<float>(0.8 * std::sin(1.3 * ph));
        tf.scale = 1.0f;
    }
    tf.exposure = 1.0f;
    tf.light_grad_x = static_cast<float>(10.0 * std::sin(0.5 * static_cast<double>(burst_idx)));
    tf.light_grad_y = static_cast<float>(5.0 * std::cos(0.7 * static_cast<double>(burst_idx)));
    // Realistic smartphone CMOS noise -> ~0.85 DN 1D profile MAD single-frame, ~0.28 DN 9-frame rolling
    tf.read_noise_sigma = 6.0f;
    tf.shot_noise_gain = 0.25f;
    return tf;
}

struct NegRow {
    std::string mode;
    double sigma_mm;
    int trial;
    LineReadout r;
};

struct PosRow {
    std::string mode;
    double true_x_mm;
    double true_amp;
    double sigma_mm;
    int trial;
    LineReadout r;
    double err_mm;
    int hit;
};

} // namespace

int main() {
    const unsigned int hw = std::max(1u, std::thread::hardware_concurrency());
    const unsigned int n_threads = std::min(hw, 8u);
    std::printf("Running Monte Carlo Warrick + Beta Peak Scoring Study on %u threads...\n", n_threads);

    const std::vector<double> sigmas = {0.6, 1.0, 1.5, 2.5};

    // ========================================================================
    // STUDY A: TRUE NEGATIVES (T = 0)
    // ========================================================================
    auto neg_spec = makeBaseSpec();
    neg_spec.lines = {
        {"C", 0.0f, 0.90f, 85.0f, 0.18f, 1.00f, 0.72f}
    };
    const auto neg_master = fia::corpus::renderMasterLfaScene(neg_spec);

    std::vector<NegRow> neg_rows;
    std::mutex neg_mtx;

    // A1: Single-Frame Negatives (N = 200 paired across all 4 sigmas)
    {
        const int N_single = 200;
        std::vector<std::thread> pool;
        for (unsigned int tid = 0; tid < n_threads; ++tid) {
            pool.emplace_back([&, tid]() {
                std::vector<fia::computers::LfaComputer> comps(sigmas.size());
                std::string err;
                for (size_t si = 0; si < sigmas.size(); ++si) {
                    comps[si].configure(makeConfigJson(sigmas[si], 1), err);
                }
                std::vector<NegRow> local;
                for (int tr = static_cast<int>(tid); tr < N_single; tr += static_cast<int>(n_threads)) {
                    auto tf = makeFrameSpec(0, tr, false);
                    auto img = fia::corpus::renderTrajectoryFrame(neg_master, tf, 10000u + static_cast<uint32_t>(tr));
                    for (size_t si = 0; si < sigmas.size(); ++si) {
                        comps[si].reset();
                        auto pkt = comps[si].compute(img.view(), {1, 33.3});
                        auto r = parseReadout(pkt);
                        if (r.ok) local.push_back({"single", sigmas[si], tr, r});
                    }
                }
                std::lock_guard<std::mutex> lk(neg_mtx);
                neg_rows.insert(neg_rows.end(), local.begin(), local.end());
            });
        }
        for (auto& th : pool) th.join();
    }

    // A2: 9-Frame Rolling Negatives (N = 60 independent hand-jittered bursts, paired across all 4 sigmas)
    {
        const int N_roll = 60;
        std::vector<std::thread> pool;
        for (unsigned int tid = 0; tid < n_threads; ++tid) {
            pool.emplace_back([&, tid]() {
                std::vector<fia::computers::LfaComputer> comps(sigmas.size());
                std::string err;
                for (size_t si = 0; si < sigmas.size(); ++si) {
                    comps[si].configure(makeConfigJson(sigmas[si], 9), err);
                }
                std::vector<NegRow> local;
                for (int tr = static_cast<int>(tid); tr < N_roll; tr += static_cast<int>(n_threads)) {
                    for (auto& c : comps) c.reset();
                    std::vector<fia::ResultPacket> last_pkts(sigmas.size());
                    for (int fi = 0; fi < 9; ++fi) {
                        auto tf = makeFrameSpec(fi, tr, true);
                        const uint32_t seed = 20000u + static_cast<uint32_t>(tr * 16 + fi);
                        auto img = fia::corpus::renderTrajectoryFrame(neg_master, tf, seed);
                        for (size_t si = 0; si < sigmas.size(); ++si) {
                            last_pkts[si] = comps[si].compute(img.view(), {static_cast<uint64_t>(fi + 1), (fi + 1) * 33.3});
                        }
                    }
                    for (size_t si = 0; si < sigmas.size(); ++si) {
                        auto r = parseReadout(last_pkts[si]);
                        if (r.ok) local.push_back({"rolling9", sigmas[si], tr, r});
                    }
                }
                std::lock_guard<std::mutex> lk(neg_mtx);
                neg_rows.insert(neg_rows.end(), local.begin(), local.end());
            });
        }
        for (auto& th : pool) th.join();
    }

    // ========================================================================
    // STUDY B: POSITIVES ACROSS AMPLITUDE x POSITION x SIGMA
    // ========================================================================
    const std::vector<double> positions = {-4.2, -5.0, -6.5, -8.0};
    const std::vector<double> amps = {1.0, 2.0, 3.0, 4.5, 7.0, 12.0, 25.0};

    // Pre-render all positive MasterScenes (4 x 7 = 28 clean scenes)
    struct PosJob {
        std::string mode;
        double true_x_mm;
        double true_amp;
        int n_trials;
        int rolling_frames;
        std::vector<double> job_sigmas;
        size_t master_idx;
    };
    std::vector<fia::corpus::MasterScene> pos_masters;
    std::vector<PosJob> pos_jobs;

    for (double px : positions) {
        for (double amp : amps) {
            auto sp = makeBaseSpec();
            sp.lines = {
                {"C",   0.0f,                  0.90f, 85.0f,                   0.18f, 1.00f, 0.72f},
                {"T_A", static_cast<float>(px), 0.90f, static_cast<float>(amp), 0.18f, 1.00f, 0.72f}
            };
            const size_t midx = pos_masters.size();
            pos_masters.push_back(fia::corpus::renderMasterLfaScene(sp));

            // Single-frame across ALL 4 sigmas (N=40 trials each)
            pos_jobs.push_back({"single", px, amp, 40, 1, sigmas, midx});

            // 9-frame rolling across faint-to-moderate amps & all 4 positions (N=16 bursts each)
            if (amp <= 7.5) {
                pos_jobs.push_back({"rolling9", px, amp, 16, 9, sigmas, midx});
            }
        }
    }

    std::vector<PosRow> pos_rows;
    std::mutex pos_mtx;
    size_t next_job = 0;
    std::mutex job_mtx;

    {
        std::vector<std::thread> pool;
        for (unsigned int tid = 0; tid < n_threads; ++tid) {
            pool.emplace_back([&]() {
                std::vector<PosRow> local;
                while (true) {
                    size_t ji = 0;
                    {
                        std::lock_guard<std::mutex> lk(job_mtx);
                        if (next_job >= pos_jobs.size()) break;
                        ji = next_job++;
                    }
                    const auto& job = pos_jobs[ji];
                    const auto& master = pos_masters[job.master_idx];
                    std::vector<fia::computers::LfaComputer> comps(job.job_sigmas.size());
                    std::string err;
                    for (size_t si = 0; si < job.job_sigmas.size(); ++si) {
                        comps[si].configure(makeConfigJson(job.job_sigmas[si], job.rolling_frames), err);
                    }

                    for (int tr = 0; tr < job.n_trials; ++tr) {
                        for (auto& c : comps) c.reset();
                        std::vector<fia::ResultPacket> last_pkts(job.job_sigmas.size());
                        for (int fi = 0; fi < job.rolling_frames; ++fi) {
                            auto tf = makeFrameSpec(fi, tr + static_cast<int>(ji * 100), job.rolling_frames > 1);
                            const uint32_t seed = 50000u + static_cast<uint32_t>(ji * 1000 + tr * 16 + fi);
                            auto img = fia::corpus::renderTrajectoryFrame(master, tf, seed);
                            for (size_t si = 0; si < job.job_sigmas.size(); ++si) {
                                last_pkts[si] = comps[si].compute(img.view(), {static_cast<uint64_t>(fi + 1), (fi + 1) * 33.3});
                            }
                        }
                        for (size_t si = 0; si < job.job_sigmas.size(); ++si) {
                            auto r = parseReadout(last_pkts[si]);
                            if (!r.ok) continue;
                            const double err_mm = r.peak_x_mm - job.true_x_mm;
                            const int hit = (r.edges_valid && std::abs(err_mm) <= 0.60) ? 1 : 0;
                            local.push_back({job.mode, job.true_x_mm, job.true_amp, job.job_sigmas[si], tr, r, err_mm, hit});
                        }
                    }
                }
                std::lock_guard<std::mutex> lk(pos_mtx);
                pos_rows.insert(pos_rows.end(), local.begin(), local.end());
            });
        }
        for (auto& th : pool) th.join();
    }

    // Write CSV outputs
    {
        std::ofstream f("research/lfa_colorimetry/data/peak_scoring_negatives.csv");
        f << "mode,sigma_mm,trial,bg_mad,ctrl_sig,edges_valid,peak_x_mm,signal,auc,snr,w_auc_mm\n";
        f << std::fixed << std::setprecision(4);
        for (const auto& row : neg_rows) {
            f << row.mode << "," << row.sigma_mm << "," << row.trial << ","
              << row.r.bg_mad << "," << row.r.ctrl_sig << "," << (row.r.edges_valid ? 1 : 0) << ","
              << row.r.peak_x_mm << "," << row.r.signal << "," << row.r.auc << ","
              << row.r.snr << "," << row.r.w_auc_mm << "\n";
        }
    }
    {
        std::ofstream f("research/lfa_colorimetry/data/peak_scoring_positives.csv");
        f << "mode,true_x_mm,true_amp,sigma_mm,trial,bg_mad,ctrl_sig,edges_valid,peak_x_mm,err_mm,hit,signal,auc,snr\n";
        f << std::fixed << std::setprecision(4);
        for (const auto& row : pos_rows) {
            f << row.mode << "," << row.true_x_mm << "," << row.true_amp << ","
              << row.sigma_mm << "," << row.trial << ","
              << row.r.bg_mad << "," << row.r.ctrl_sig << "," << (row.r.edges_valid ? 1 : 0) << ","
              << row.r.peak_x_mm << "," << row.err_mm << "," << row.hit << ","
              << row.r.signal << "," << row.r.auc << "," << row.r.snr << "\n";
        }
    }

    // Print crisp summary statistics to stdout
    auto quantile = [](std::vector<double> v, double q) -> double {
        if (v.empty()) return 0.0;
        std::sort(v.begin(), v.end());
        const double pos = q * static_cast<double>(v.size() - 1);
        const size_t lo = static_cast<size_t>(std::floor(pos));
        const size_t hi = std::min(v.size() - 1, lo + 1);
        const double frac = pos - static_cast<double>(lo);
        return v[lo] * (1.0 - frac) + v[hi] * frac;
    };

    std::printf("\n=== STUDY A: TRUE NEGATIVES (T = 0, Control = 85 DN, Pure Warrick + Beta) ===\n");
    std::printf("%-9s %-6s | %-5s | %-7s | %-9s | %-15s | %-15s | %-13s\n",
                "Mode", "Sigma", "N", "bgMAD", "Warrick%", "peak_x mean±SD", "signal mean/P95", "AUC mean/P95");
    for (const std::string& mode : {"single", "rolling9"}) {
        for (double s : sigmas) {
            std::vector<double> mads, xs, sigs, aucs;
            int n = 0, n_valid = 0;
            for (const auto& row : neg_rows) {
                if (row.mode != mode || std::abs(row.sigma_mm - s) > 1e-6) continue;
                ++n;
                mads.push_back(row.r.bg_mad);
                sigs.push_back(row.r.signal);
                aucs.push_back(row.r.auc);
                if (row.r.edges_valid) {
                    ++n_valid;
                    xs.push_back(row.r.peak_x_mm);
                }
            }
            auto meanOf = [](const std::vector<double>& v) {
                if (v.empty()) return 0.0;
                double sum = 0.0;
                for (double x : v) sum += x;
                return sum / static_cast<double>(v.size());
            };
            auto sdOf = [&](const std::vector<double>& v) {
                if (v.size() < 2) return 0.0;
                double mu = meanOf(v), ss = 0.0;
                for (double x : v) ss += (x - mu) * (x - mu);
                return std::sqrt(ss / static_cast<double>(v.size() - 1));
            };
            std::printf("%-9s %-6.1f | %-5d | %-7.3f | %6.1f%%   | %6.2f ± %-5.2f  | %5.2f / %-6.2f  | %5.1f / %-6.1f\n",
                        mode.c_str(), s, n, meanOf(mads), 100.0 * n_valid / std::max(1, n),
                        meanOf(xs), sdOf(xs), meanOf(sigs), quantile(sigs, 0.95),
                        meanOf(aucs), quantile(aucs, 0.95));
        }
    }

    std::printf("\n=== STUDY B: POSITIVE TRUE-PEAK HIT RATE (|err| <= 0.60 mm) ===\n");
    for (const std::string& mode : {"single", "rolling9"}) {
        std::printf("\n--- Mode: %s ---\n", mode.c_str());
        std::printf("%-7s %-6s | %8s | %8s | %8s | %8s\n",
                    "Pos(mm)", "Amp", "sig=0.6", "sig=1.0", "sig=1.5", "sig=2.5");
        for (double px : positions) {
            for (double amp : amps) {
                if (mode == "rolling9" && amp > 7.5) continue;
                std::printf("%+6.1f  %5.1f  |", px, amp);
                for (double s : sigmas) {
                    int n = 0, hits = 0;
                    for (const auto& row : pos_rows) {
                        if (row.mode == mode && std::abs(row.true_x_mm - px) < 1e-6 &&
                            std::abs(row.true_amp - amp) < 1e-6 && std::abs(row.sigma_mm - s) < 1e-6) {
                            ++n;
                            hits += row.hit;
                        }
                    }
                    std::printf("  %5.1f%%  |", 100.0 * hits / std::max(1, n));
                }
                std::printf("\n");
            }
        }
    }

    std::printf("\nWrote %zu negative rows and %zu positive rows to research/lfa_colorimetry/data/.\n",
                neg_rows.size(), pos_rows.size());
    return 0;
}
