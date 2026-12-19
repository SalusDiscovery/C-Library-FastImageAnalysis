% Auto-generated from tools/include/fia/tools/signal.hpp by tools/autogen_rfia.py
\encoding{UTF-8}
\name{fia_signal_window_auc}
\alias{fia_signal_window_auc}
\title{Evaluate a single window y[win_start }
\description{
Evaluate a single window y[win_start .. win_start + win_width - 1] using the Warrick endpoint-chord crossing rule (exact match to R window.auc).
}
\usage{
fia_signal_window_auc(y, win_start, win_width, subtract_chord = FALSE, y_precision = 1e-4)
}
\arguments{
  \item{y}{Numeric 1D vector.}
  \item{win_start}{Integer scalar.}
  \item{win_width}{Integer scalar. Range: \code{>= 3; slider ..201}.}
  \item{subtract_chord}{Logical scalar. Default: FALSE.}
  \item{y_precision}{Numeric scalar. Default: 1e-4. Range: \code{>= 0; slider ..1}.}
}
\value{
Named \code{list} (class \code{fia_window_peak_auc}) with fields: \code{valid, x1, x2, peak_index, peak_sub_index, peak_max, chord_m, chord_b, chord_at_peak, auc, auc_to_zero, auc_above_chord}.
}
\details{
Wraps C++17 \code{fia::tools::evalWindowAUC()} defined in \code{tools/include/fia/tools/signal.hpp}.
All spatial coordinates use (0, 0) at the upper-left corner with +x right and +y down.
}
\seealso{\code{\link{fia_list_tools}}, \code{\link{fia_workflow}}, \code{\link{fia_inspect}}}
