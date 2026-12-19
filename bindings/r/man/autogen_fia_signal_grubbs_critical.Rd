% Auto-generated from tools/include/fia/tools/signal.hpp by tools/autogen_rfia.py
\encoding{UTF-8}
\name{fia_signal_grubbs_critical}
\alias{fia_signal_grubbs_critical}
\title{One-sided upper Grubbs / ESD critical value G_crit(n, alpha) for sample size n >= 3}
\description{
One-sided upper Grubbs / ESD critical value G_crit(n, alpha) for sample size n >= 3.
}
\usage{
fia_signal_grubbs_critical(n, alpha)
}
\arguments{
  \item{n}{Sample size (>= 3) (Integer scalar.) Range: \code{>= 3; slider ..1000}.}
  \item{alpha}{Significance level in (0, 1) (Numeric scalar.) Range: \code{(0, 1)}.}
}
\value{
Numeric scalar.
}
\details{
Wraps C++17 \code{fia::tools::grubbsUpperCriticalValue()} defined in \code{tools/include/fia/tools/signal.hpp}.
All spatial coordinates use (0, 0) at the upper-left corner with +x right and +y down.
}
\seealso{\code{\link{fia_list_tools}}, \code{\link{fia_workflow}}, \code{\link{fia_inspect}}}
