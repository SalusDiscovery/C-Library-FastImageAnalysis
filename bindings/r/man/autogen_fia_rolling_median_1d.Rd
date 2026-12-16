% Auto-generated from tools/include/fia/tools/signal.hpp by tools/autogen_rfia.py
\encoding{UTF-8}
\name{fia_rolling_median_1d}
\alias{fia_rolling_median_1d}
\title{Centered 1D rolling median matching jbase.rollingMedian(x, window_size) with edge padding}
\description{
Centered 1D rolling median matching jbase.rollingMedian(x, window_size) with edge padding.
}
\usage{
fia_rolling_median_1d(x, window_size)
}
\arguments{
  \item{x}{Numeric 1D vector.}
  \item{window_size}{Integer scalar.}
}
\value{
Numeric vector.
}
\details{
Wraps C++17 \code{fia::tools::rollingMedian1D()} defined in \code{tools/include/fia/tools/signal.hpp}.
All spatial coordinates use (0, 0) at the upper-left corner with +x right and +y down.
}
\seealso{\code{\link{fia_list_tools}}, \code{\link{fia_workflow}}, \code{\link{fia_inspect}}}
