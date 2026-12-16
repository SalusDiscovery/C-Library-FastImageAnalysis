% Auto-generated from tools/include/fia/tools/snap_engine.hpp by tools/autogen_rfia.py
\encoding{UTF-8}
\name{fia_snap_robust_weight}
\alias{fia_snap_robust_weight}
\title{C++ fia::tools::snapRobustWeight wrapper}
\description{
Auto-wrapped C++17 primitive fia::tools::snapRobustWeight() from tools/include/fia/tools/snap_engine.hpp.
}
\usage{
fia_snap_robust_weight(r, mode, delta, power_p)
}
\arguments{
  \item{r}{Numeric scalar.}
  \item{mode}{Character string (RobustWeightMode). One of: \code{"huber", "cauchy", "generalized_power", "tukey_biweight"}.}
  \item{delta}{Numeric scalar.}
  \item{power_p}{Numeric scalar.}
}
\value{
Numeric scalar.
}
\details{
Wraps C++17 \code{fia::tools::snapRobustWeight()} defined in \code{tools/include/fia/tools/snap_engine.hpp}.
All spatial coordinates use (0, 0) at the upper-left corner with +x right and +y down.
}
\seealso{\code{\link{fia_list_tools}}, \code{\link{fia_workflow}}, \code{\link{fia_inspect}}}
