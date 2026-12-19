% Auto-generated from tools/include/fia/tools/signal.hpp by tools/autogen_rfia.py
\encoding{UTF-8}
\name{fia_signal_peaks_auc}
\alias{fia_signal_peaks_auc}
\title{Centered rolling window peak & shoulder detector (exact match to R find.peaks): deduplicates...}
\description{
Centered rolling window peak & shoulder detector (exact match to R find.peaks): deduplicates unique (x1, x2, peak_index) peaks with auc > 0, sorted descending by auc, then peak_max, then ascending peak_index.
}
\usage{
fia_signal_peaks_auc(y, win_width = 15, subtract_chord = FALSE, y_precision = 1e-4)
}
\arguments{
  \item{y}{Numeric 1D vector.}
  \item{win_width}{Rolling search window width in samples (wider merges close peaks) (Integer scalar. Default: 15.) Range: \code{>= 3; slider ..201}.}
  \item{subtract_chord}{TRUE integrates AUC above the local endpoint chord; FALSE integrates down to y = 0 (Logical scalar. Default: FALSE.)}
  \item{y_precision}{Tolerance for chord-crossing shoulder detection (Numeric scalar. Default: 1e-4.) Range: \code{>= 0; slider ..1}.}
}
\value{
A \code{data.table} with columns derived from \code{WindowPeakAUC} (\code{valid, x1, x2, peak_index, peak_sub_index, peak_max, chord_m, chord_b, chord_at_peak, auc, auc_to_zero, auc_above_chord}).
}
\details{
Wraps C++17 \code{fia::tools::findPeaksWindowAUC()} defined in \code{tools/include/fia/tools/signal.hpp}.
All spatial coordinates use (0, 0) at the upper-left corner with +x right and +y down.
}
\seealso{\code{\link{fia_list_tools}}, \code{\link{fia_workflow}}, \code{\link{fia_inspect}}}
