% Auto-generated from tools/include/fia/tools/geometry.hpp by tools/autogen_rfia.py
\encoding{UTF-8}
\name{fia_signal_resample}
\alias{fia_signal_resample}
\title{Linearly resample a 1D float vector to `target_len` points}
\description{
Linearly resample a 1D float vector to `target_len` points.
}
\usage{
fia_signal_resample(src, target_len)
}
\arguments{
  \item{src}{Numeric 1D vector.}
  \item{target_len}{Desired number of output samples (Integer scalar.) Range: \code{>= 2; slider ..4096}.}
}
\value{
Numeric vector.
}
\details{
Wraps C++17 \code{fia::tools::resampleLinear1D()} defined in \code{tools/include/fia/tools/geometry.hpp}.
All spatial coordinates use (0, 0) at the upper-left corner with +x right and +y down.
}
\seealso{\code{\link{fia_list_tools}}, \code{\link{fia_workflow}}, \code{\link{fia_inspect}}}
