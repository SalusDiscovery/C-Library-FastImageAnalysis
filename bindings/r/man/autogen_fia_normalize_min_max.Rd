% Auto-generated from tools/include/fia/tools/signal.hpp by tools/autogen_rfia.py
\encoding{UTF-8}
\name{fia_normalize_min_max}
\alias{fia_normalize_min_max}
\title{Min-max normalize a vector to [0, 1]}
\description{
Min-max normalize a vector to [0, 1]. Returns zeros if constant.
}
\usage{
fia_normalize_min_max(x)
}
\arguments{
  \item{x}{Numeric 1D vector.}
}
\value{
Numeric vector.
}
\details{
Wraps C++17 \code{fia::tools::normalizeMinMax()} defined in \code{tools/include/fia/tools/signal.hpp}.
All spatial coordinates use (0, 0) at the upper-left corner with +x right and +y down.
}
\seealso{\code{\link{fia_list_tools}}, \code{\link{fia_workflow}}, \code{\link{fia_inspect}}}
