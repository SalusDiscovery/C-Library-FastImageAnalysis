% Auto-generated from tools/include/fia/tools/signal.hpp by tools/autogen_rfia.py
\encoding{UTF-8}
\name{fia_signal_roll_auc_diff}
\alias{fia_signal_roll_auc_diff}
\title{C++ fia::tools::rollingAUCDiff wrapper}
\description{
Auto-wrapped C++17 primitive fia::tools::rollingAUCDiff() from tools/include/fia/tools/signal.hpp.
}
\usage{
fia_signal_roll_auc_diff(y, window_size = 8)
}
\arguments{
  \item{y}{Numeric 1D vector.}
  \item{window_size}{Rolling chord window width in samples (Integer scalar. Default: 8.) Range: \code{>= 3; slider ..101}.}
}
\value{
Numeric vector.
}
\details{
Wraps C++17 \code{fia::tools::rollingAUCDiff()} defined in \code{tools/include/fia/tools/signal.hpp}.
All spatial coordinates use (0, 0) at the upper-left corner with +x right and +y down.
}
\seealso{\code{\link{fia_list_tools}}, \code{\link{fia_workflow}}, \code{\link{fia_inspect}}}
