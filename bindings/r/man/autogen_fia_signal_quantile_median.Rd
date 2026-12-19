% Auto-generated from tools/include/fia/tools/signal.hpp by tools/autogen_rfia.py
\encoding{UTF-8}
\name{fia_signal_quantile_median}
\alias{fia_signal_quantile_median}
\title{Median of values falling within [quantile(q_lo), quantile(q_hi)] (jbase.quantile_median)}
\description{
Median of values falling within [quantile(q_lo), quantile(q_hi)] (jbase.quantile_median).
}
\usage{
fia_signal_quantile_median(x, q_lo = 0.5, q_hi = 1.0)
}
\arguments{
  \item{x}{Numeric 1D vector.}
  \item{q_lo}{Lower quantile cutoff in [0, 1] (inclusive) (Numeric scalar. Default: 0.5.) Range: \code{[0, 1]}.}
  \item{q_hi}{Upper quantile cutoff in [0, 1] (inclusive) (Numeric scalar. Default: 1.0.) Range: \code{[0, 1]}.}
}
\value{
Numeric scalar.
}
\details{
Wraps C++17 \code{fia::tools::quantileMedian()} defined in \code{tools/include/fia/tools/signal.hpp}.
All spatial coordinates use (0, 0) at the upper-left corner with +x right and +y down.
}
\seealso{\code{\link{fia_list_tools}}, \code{\link{fia_workflow}}, \code{\link{fia_inspect}}}
