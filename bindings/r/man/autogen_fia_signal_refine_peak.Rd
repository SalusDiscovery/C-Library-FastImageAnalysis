% Auto-generated from tools/include/fia/tools/signal.hpp by tools/autogen_rfia.py
\encoding{UTF-8}
\name{fia_signal_refine_peak}
\alias{fia_signal_refine_peak}
\title{Parabolic (3-point quadratic) sub-pixel peak refinement around `peak_idx`}
\description{
Parabolic (3-point quadratic) sub-pixel peak refinement around `peak_idx`.
}
\usage{
fia_signal_refine_peak(y, peak_idx)
}
\arguments{
  \item{y}{Numeric 1D vector.}
  \item{peak_idx}{Integer sample index of the peak center to refine (Integer scalar.)}
}
\value{
Named \code{list} (class \code{fia_subpixel_peak_1d}) with fields: \code{valid, index, sub_index, value}.
}
\details{
Wraps C++17 \code{fia::tools::refinePeakParabolic1D()} defined in \code{tools/include/fia/tools/signal.hpp}.
All spatial coordinates use (0, 0) at the upper-left corner with +x right and +y down.
}
\seealso{\code{\link{fia_list_tools}}, \code{\link{fia_workflow}}, \code{\link{fia_inspect}}}
