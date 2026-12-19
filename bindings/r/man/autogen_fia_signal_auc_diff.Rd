% Auto-generated from tools/include/fia/tools/signal.hpp by tools/autogen_rfia.py
\encoding{UTF-8}
\name{fia_signal_auc_diff}
\alias{fia_signal_auc_diff}
\title{Chord-minus-curve curvature integral (jbase.AUCdiff & jbase.rollAUCdiff)}
\description{
Chord-minus-curve curvature integral (jbase.AUCdiff & jbase.rollAUCdiff).
}
\usage{
fia_signal_auc_diff(y, idx_start, idx_end)
}
\arguments{
  \item{y}{Numeric 1D vector.}
  \item{idx_start}{Starting sample index of chord interval (inclusive) (Integer scalar.)}
  \item{idx_end}{Ending sample index of chord interval (inclusive) (Integer scalar.)}
}
\value{
Numeric scalar.
}
\details{
Wraps C++17 \code{fia::tools::aucDiff()} defined in \code{tools/include/fia/tools/signal.hpp}.
All spatial coordinates use (0, 0) at the upper-left corner with +x right and +y down.
}
\seealso{\code{\link{fia_list_tools}}, \code{\link{fia_workflow}}, \code{\link{fia_inspect}}}
