% Auto-generated from tools/include/fia/tools/signal.hpp by tools/autogen_rfia.py
\encoding{UTF-8}
\name{fia_signal_first_up_crossing}
\alias{fia_signal_first_up_crossing}
\title{Linearly interpolated threshold crossings (matches jbase.py & .Rprofile::findFirst*Crossing)}
\description{
Linearly interpolated threshold crossings (matches jbase.py & .Rprofile::findFirst*Crossing).
}
\usage{
fia_signal_first_up_crossing(x, y, thresh, undetected_val = -1.0)
}
\arguments{
  \item{x}{Numeric 1D vector.}
  \item{y}{Numeric 1D vector.}
  \item{thresh}{Threshold level to detect upward crossing (Numeric scalar.)}
  \item{undetected_val}{Sentinel value returned when no upward crossing occurs (Numeric scalar. Default: -1.0.)}
}
\value{
Numeric scalar.
}
\details{
Wraps C++17 \code{fia::tools::findFirstUpCrossing()} defined in \code{tools/include/fia/tools/signal.hpp}.
All spatial coordinates use (0, 0) at the upper-left corner with +x right and +y down.
}
\seealso{\code{\link{fia_list_tools}}, \code{\link{fia_workflow}}, \code{\link{fia_inspect}}}
