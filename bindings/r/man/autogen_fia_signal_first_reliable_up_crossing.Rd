% Auto-generated from tools/include/fia/tools/signal.hpp by tools/autogen_rfia.py
\encoding{UTF-8}
\name{fia_signal_first_reliable_up_crossing}
\alias{fia_signal_first_reliable_up_crossing}
\title{C++ fia::tools::findFirstReliableUpCrossing wrapper}
\description{
Auto-wrapped C++17 primitive fia::tools::findFirstReliableUpCrossing() from tools/include/fia/tools/signal.hpp.
}
\usage{
fia_signal_first_reliable_up_crossing(x, y, thresh, min_consecutive = 1, undetected_val = -1.0)
}
\arguments{
  \item{x}{Numeric 1D vector.}
  \item{y}{Numeric 1D vector.}
  \item{thresh}{Threshold level to detect sustained upward crossing (Numeric scalar.)}
  \item{min_consecutive}{Minimum consecutive samples staying >= thresh to confirm crossing (Integer scalar. Default: 1.) Range: \code{>= 1; slider ..50}.}
  \item{undetected_val}{Sentinel value returned when no reliable crossing occurs (Numeric scalar. Default: -1.0.)}
}
\value{
Numeric scalar.
}
\details{
Wraps C++17 \code{fia::tools::findFirstReliableUpCrossing()} defined in \code{tools/include/fia/tools/signal.hpp}.
All spatial coordinates use (0, 0) at the upper-left corner with +x right and +y down.
}
\seealso{\code{\link{fia_list_tools}}, \code{\link{fia_workflow}}, \code{\link{fia_inspect}}}
