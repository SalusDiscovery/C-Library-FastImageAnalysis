% Auto-generated from tools/include/fia/tools/signal.hpp by tools/autogen_rfia.py
\encoding{UTF-8}
\name{fia_signal_weighted_quantile}
\alias{fia_signal_weighted_quantile}
\title{Weighted percentile/quantile in [0, 1] (matches .Rprofile::weighted.percentile)}
\description{
Weighted percentile/quantile in [0, 1] (matches .Rprofile::weighted.percentile).
}
\usage{
fia_signal_weighted_quantile(x, weights, q = 0.5)
}
\arguments{
  \item{x}{Numeric 1D vector.}
  \item{weights}{Numeric 1D vector.}
  \item{q}{Target weighted quantile probability in [0, 1] (Numeric scalar. Default: 0.5.) Range: \code{[0, 1]}.}
}
\value{
Numeric scalar.
}
\details{
Wraps C++17 \code{fia::tools::weightedQuantile()} defined in \code{tools/include/fia/tools/signal.hpp}.
All spatial coordinates use (0, 0) at the upper-left corner with +x right and +y down.
}
\seealso{\code{\link{fia_list_tools}}, \code{\link{fia_workflow}}, \code{\link{fia_inspect}}}
