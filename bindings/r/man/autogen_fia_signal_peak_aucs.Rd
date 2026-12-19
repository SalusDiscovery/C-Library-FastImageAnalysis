% Auto-generated from tools/include/fia/tools/signal.hpp by tools/autogen_rfia.py
\encoding{UTF-8}
\name{fia_signal_peak_aucs}
\alias{fia_signal_peak_aucs}
\title{Automated peak/valley boundary detection + trapezoidal peak AUC integration (.Rprofile::calc...}
\description{
Automated peak/valley boundary detection + trapezoidal peak AUC integration (.Rprofile::calculate.peak.AUCs). If x is empty, assumes unit spacing (0, 1, ..., n-1).
}
\usage{
fia_signal_peak_aucs(x, y, peak_neigh_lim = 5, valley_neigh_lim = 5, min_h = 0.1, min_h_rel = TRUE, interpolate_bounds = TRUE)
}
\arguments{
  \item{x}{Numeric 1D vector.}
  \item{y}{Numeric 1D vector.}
  \item{peak_neigh_lim}{Minimum sample spacing between detected peaks (Integer scalar. Default: 5.) Range: \code{>= 1; slider ..100}.}
  \item{valley_neigh_lim}{Minimum sample spacing between flanking boundary valleys (Integer scalar. Default: 5.) Range: \code{>= 1; slider ..100}.}
  \item{min_h}{Minimum peak height (relative to max(y) when min_h_rel = TRUE) (Numeric scalar. Default: 0.1.) Range: \code{slider 0..1}.}
  \item{min_h_rel}{TRUE treats min_h as a fraction of max(y); FALSE treats min_h as absolute (Logical scalar. Default: TRUE.)}
  \item{interpolate_bounds}{TRUE interpolates exact valley crossing endpoints before integrating (Logical scalar. Default: TRUE.)}
}
\value{
A \code{data.table} with columns derived from \code{PeakAUCResult} (\code{peak_index, peak_x, peak_y, left_x, right_x, auc, total_auc}).
}
\details{
Wraps C++17 \code{fia::tools::calculatePeakAUCs()} defined in \code{tools/include/fia/tools/signal.hpp}.
All spatial coordinates use (0, 0) at the upper-left corner with +x right and +y down.
}
\seealso{\code{\link{fia_list_tools}}, \code{\link{fia_workflow}}, \code{\link{fia_inspect}}}
