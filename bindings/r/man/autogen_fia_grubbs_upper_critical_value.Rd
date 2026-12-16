% Auto-generated from tools/include/fia/tools/signal.hpp by tools/autogen_rfia.py
\encoding{UTF-8}
\name{fia_grubbs_upper_critical_value}
\alias{fia_grubbs_upper_critical_value}
\title{One-sided upper Grubbs / ESD critical value G_crit(n, alpha) for sample size n >= 3}
\description{
One-sided upper Grubbs / ESD critical value G_crit(n, alpha) for sample size n >= 3.
}
\usage{
fia_grubbs_upper_critical_value(n, alpha)
}
\arguments{
  \item{n}{Integer scalar.}
  \item{alpha}{Numeric scalar.}
}
\value{
Numeric scalar.
}
\details{
Wraps C++17 \code{fia::tools::grubbsUpperCriticalValue()} defined in \code{tools/include/fia/tools/signal.hpp}.
All spatial coordinates use (0, 0) at the upper-left corner with +x right and +y down.
}
\seealso{\code{\link{fia_list_tools}}, \code{\link{fia_workflow}}, \code{\link{fia_inspect}}}
