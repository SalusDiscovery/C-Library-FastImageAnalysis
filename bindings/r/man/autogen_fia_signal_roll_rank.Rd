% Auto-generated from tools/include/fia/tools/signal.hpp by tools/autogen_rfia.py
\encoding{UTF-8}
\name{fia_signal_roll_rank}
\alias{fia_signal_roll_rank}
\title{C++ fia::tools::rollingRank1D wrapper}
\description{
Auto-wrapped C++17 primitive fia::tools::rollingRank1D() from tools/include/fia/tools/signal.hpp.
}
\usage{
fia_signal_roll_rank(x, window_size, align = "center")
}
\arguments{
  \item{x}{Numeric 1D vector.}
  \item{window_size}{Rolling window width in samples (Integer scalar.) Range: \code{>= 1; slider ..101}.}
  \item{align}{Window alignment relative to each index: center, left, or right (Character string (RollAlign). One of: \code{"center", "left", "right"}. Default: \code{"center"}.)}
}
\value{
Numeric vector.
}
\details{
Wraps C++17 \code{fia::tools::rollingRank1D()} defined in \code{tools/include/fia/tools/signal.hpp}.
All spatial coordinates use (0, 0) at the upper-left corner with +x right and +y down.
}
\seealso{\code{\link{fia_list_tools}}, \code{\link{fia_workflow}}, \code{\link{fia_inspect}}}
