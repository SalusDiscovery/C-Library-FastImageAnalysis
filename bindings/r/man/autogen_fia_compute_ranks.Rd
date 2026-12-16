% Auto-generated from tools/include/fia/tools/signal.hpp by tools/autogen_rfia.py
\encoding{UTF-8}
\name{fia_compute_ranks}
\alias{fia_compute_ranks}
\title{Average tie-breaking 1-based ranks (matches R rank() and jbase.getRanks())}
\description{
Average tie-breaking 1-based ranks (matches R rank() and jbase.getRanks()).
}
\usage{
fia_compute_ranks(x)
}
\arguments{
  \item{x}{Numeric 1D vector.}
}
\value{
Numeric vector.
}
\details{
Wraps C++17 \code{fia::tools::computeRanks()} defined in \code{tools/include/fia/tools/signal.hpp}.
All spatial coordinates use (0, 0) at the upper-left corner with +x right and +y down.
}
\seealso{\code{\link{fia_list_tools}}, \code{\link{fia_workflow}}, \code{\link{fia_inspect}}}
