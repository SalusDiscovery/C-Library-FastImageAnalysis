% Auto-generated from tools/include/fia/tools/signal.hpp by tools/autogen_rfia.py
\encoding{UTF-8}
\name{fia_signal_max_peak_in_window}
\alias{fia_signal_max_peak_in_window}
\title{Find the maximum in y[idx_start..idx_end] (inclusive, clamped) with sub-pixel parabolic refi...}
\description{
Find the maximum in y[idx_start..idx_end] (inclusive, clamped) with sub-pixel parabolic refinement.
}
\usage{
fia_signal_max_peak_in_window(y, idx_start, idx_end)
}
\arguments{
  \item{y}{Numeric 1D vector.}
  \item{idx_start}{Starting sample index of search window (inclusive) (Integer scalar.)}
  \item{idx_end}{Ending sample index of search window (inclusive) (Integer scalar.)}
}
\value{
Named \code{list} (class \code{fia_subpixel_peak_1d}) with fields: \code{valid, index, sub_index, value}.
}
\details{
Wraps C++17 \code{fia::tools::findMaxPeakInWindow1D()} defined in \code{tools/include/fia/tools/signal.hpp}.
All spatial coordinates use (0, 0) at the upper-left corner with +x right and +y down.
}
\seealso{\code{\link{fia_list_tools}}, \code{\link{fia_workflow}}, \code{\link{fia_inspect}}}
