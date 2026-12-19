% Auto-generated from tools/include/fia/tools/signal.hpp by tools/autogen_rfia.py
\encoding{UTF-8}
\name{fia_signal_roll_median}
\alias{fia_signal_roll_median}
\title{Centered 1D rolling median matching jbase.rollingMedian(x, window_size) with edge padding}
\description{
Centered 1D rolling median matching jbase.rollingMedian(x, window_size) with edge padding.
}
\usage{
fia_signal_roll_median(x, window_size)
}
\arguments{
  \item{x}{Numeric 1D vector.}
  \item{window_size}{Rolling median window length in samples (Integer scalar.) Range: \code{>= 1; slider ..101}.}
}
\value{
Numeric vector.
}
\details{
Wraps C++17 \code{fia::tools::rollingMedian1D()} defined in \code{tools/include/fia/tools/signal.hpp}.
All spatial coordinates use (0, 0) at the upper-left corner with +x right and +y down.
}
\seealso{\code{\link{fia_list_tools}}, \code{\link{fia_workflow}}, \code{\link{fia_inspect}}}
