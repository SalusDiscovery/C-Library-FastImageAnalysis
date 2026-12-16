% Auto-generated from tools/include/fia/tools/snap_engine.hpp by tools/autogen_rfia.py
\encoding{UTF-8}
\name{fia_snap_project_polarity}
\alias{fia_snap_project_polarity}
\title{Project a signed gradient along the migration direction (outward: +G.N_out, inward: -G.N_out...}
\description{
Project a signed gradient along the migration direction (outward: +G.N_out, inward: -G.N_out) using StartLight (intensity drops) / StartDark (intensity rises) / StartAny.
}
\usage{
fia_snap_project_polarity(signed_migration_grad, polarity)
}
\arguments{
  \item{signed_migration_grad}{Numeric scalar.}
  \item{polarity}{Character string (EdgePolarity). One of: \code{"start_any", "start_light", "start_dark"}.}
}
\value{
Numeric scalar.
}
\details{
Wraps C++17 \code{fia::tools::snapProjectPolarity()} defined in \code{tools/include/fia/tools/snap_engine.hpp}.
All spatial coordinates use (0, 0) at the upper-left corner with +x right and +y down.
}
\seealso{\code{\link{fia_list_tools}}, \code{\link{fia_workflow}}, \code{\link{fia_inspect}}}
