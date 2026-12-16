% Auto-generated from tools/include/fia/tools/geometry.hpp by tools/autogen_rfia.py
\encoding{UTF-8}
\name{fia_resample_linear_1d}
\alias{fia_resample_linear_1d}
\title{Linearly resample a 1D float vector to `target_len` points}
\description{
Linearly resample a 1D float vector to `target_len` points.
}
\usage{
fia_resample_linear_1d(src, target_len)
}
\arguments{
  \item{src}{Numeric 1D vector.}
  \item{target_len}{Integer scalar.}
}
\value{
Numeric vector.
}
\details{
Wraps C++17 \code{fia::tools::resampleLinear1D()} defined in \code{tools/include/fia/tools/geometry.hpp}.
All spatial coordinates use (0, 0) at the upper-left corner with +x right and +y down.
}
\seealso{\code{\link{fia_list_tools}}, \code{\link{fia_workflow}}, \code{\link{fia_inspect}}}
