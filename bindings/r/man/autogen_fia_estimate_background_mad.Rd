% Auto-generated from tools/include/fia/tools/signal.hpp by tools/autogen_rfia.py
\encoding{UTF-8}
\name{fia_estimate_background_mad}
\alias{fia_estimate_background_mad}
\title{Automatic quiet-background noise-floor estimator (matches jbase.getBGMad): computes centered...}
\description{
Automatic quiet-background noise-floor estimator (matches jbase.getBGMad): computes centered rolling MAD (window=n_mad), sorts valid MADs, and returns the MAD at the minimum rolling range plateau (window=n_range).
}
\usage{
fia_estimate_background_mad(x, n_mad = 5, n_range = 7)
}
\arguments{
  \item{x}{Numeric 1D vector.}
  \item{n_mad}{Integer scalar. Default: 5.}
  \item{n_range}{Integer scalar. Default: 7.}
}
\value{
Numeric scalar.
}
\details{
Wraps C++17 \code{fia::tools::estimateBackgroundMAD()} defined in \code{tools/include/fia/tools/signal.hpp}.
All spatial coordinates use (0, 0) at the upper-left corner with +x right and +y down.
}
\seealso{\code{\link{fia_list_tools}}, \code{\link{fia_workflow}}, \code{\link{fia_inspect}}}
