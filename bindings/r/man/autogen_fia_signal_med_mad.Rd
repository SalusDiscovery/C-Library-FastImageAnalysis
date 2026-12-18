% Auto-generated from tools/include/fia/tools/signal.hpp by tools/autogen_rfia.py
\encoding{UTF-8}
\name{fia_signal_med_mad}
\alias{fia_signal_med_mad}
\title{Robust location and scale (matches jbase.med_mad and .Rprofile::myMAD)}
\description{
Robust location and scale (matches jbase.med_mad and .Rprofile::myMAD).
}
\usage{
fia_signal_med_mad(x)
}
\arguments{
  \item{x}{Numeric 1D vector.}
}
\value{
Named \code{list} (class \code{fia_med_mad_result}) with fields: \code{median, mad}.
}
\details{
Wraps C++17 \code{fia::tools::medMAD()} defined in \code{tools/include/fia/tools/signal.hpp}.
All spatial coordinates use (0, 0) at the upper-left corner with +x right and +y down.
}
\seealso{\code{\link{fia_list_tools}}, \code{\link{fia_workflow}}, \code{\link{fia_inspect}}}
