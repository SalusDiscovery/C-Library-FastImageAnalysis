% Auto-generated from tools/include/fia/tools/signal.hpp by tools/autogen_rfia.py
\encoding{UTF-8}
\name{fia_signal_roll_gaussian}
\alias{fia_signal_roll_gaussian}
\title{1D Gaussian smoothing matching jbase.rollGaussian(x, w): sigma = w / 2, kernel half-width = ...}
\description{
1D Gaussian smoothing matching jbase.rollGaussian(x, w): sigma = w / 2, kernel half-width = 5 * round(w), edge-replication padding.
}
\usage{
fia_signal_roll_gaussian(x, w)
}
\arguments{
  \item{x}{Numeric 1D vector.}
  \item{w}{Gaussian width parameter in samples (sigma = w / 2) (Numeric scalar.) Range: \code{> 0; slider ..50}.}
}
\value{
Numeric vector.
}
\details{
Wraps C++17 \code{fia::tools::rollGaussian1D()} defined in \code{tools/include/fia/tools/signal.hpp}.
All spatial coordinates use (0, 0) at the upper-left corner with +x right and +y down.
}
\seealso{\code{\link{fia_list_tools}}, \code{\link{fia_workflow}}, \code{\link{fia_inspect}}}
