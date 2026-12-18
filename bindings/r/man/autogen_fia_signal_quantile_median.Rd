% Auto-generated from tools/include/fia/tools/signal.hpp by tools/autogen_rfia.py
\encoding{UTF-8}
\name{fia_signal_quantile_median}
\alias{fia_signal_quantile_median}
\title{C++ fia::tools::quantileMedian wrapper}
\description{
Auto-wrapped C++17 primitive fia::tools::quantileMedian() from tools/include/fia/tools/signal.hpp.
}
\usage{
fia_signal_quantile_median(x, q_lo = 0.5, q_hi = 1.0)
}
\arguments{
  \item{x}{Numeric 1D vector.}
  \item{q_lo}{Numeric scalar. Default: 0.5.}
  \item{q_hi}{Numeric scalar. Default: 1.0.}
}
\value{
Numeric scalar.
}
\details{
Wraps C++17 \code{fia::tools::quantileMedian()} defined in \code{tools/include/fia/tools/signal.hpp}.
All spatial coordinates use (0, 0) at the upper-left corner with +x right and +y down.
}
\seealso{\code{\link{fia_list_tools}}, \code{\link{fia_workflow}}, \code{\link{fia_inspect}}}
