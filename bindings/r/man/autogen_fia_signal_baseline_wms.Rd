% Auto-generated from tools/include/fia/tools/signal.hpp by tools/autogen_rfia.py
\encoding{UTF-8}
\name{fia_signal_baseline_wms}
\alias{fia_signal_baseline_wms}
\title{Single-pass asymmetric weighted-Gaussian background subtraction (matches .Rprofile::weighted...}
\description{
Single-pass asymmetric weighted-Gaussian background subtraction (matches .Rprofile::weightedMeanSubtraction). If custom_weights is empty, computes weights = 1 / pow^(x - smooth) automatically.
}
\usage{
fia_signal_baseline_wms(x, width, pow_base = 2.0, reflect = TRUE, custom_weights = NULL)
}
\arguments{
  \item{x}{Numeric 1D vector.}
  \item{width}{Gaussian smoothing width in samples for baseline interpolation (Numeric scalar.) Range: \code{> 0; slider ..200}.}
  \item{pow_base}{Base b in automatic downweighting 1 / b^(x - smooth) (>1 suppresses positive peaks) (Numeric scalar. Default: 2.0.) Range: \code{> 0; slider ..10}.}
  \item{reflect}{TRUE uses mirror-reflected boundary padding; FALSE uses edge clamping (Logical scalar. Default: TRUE.)}
  \item{custom_weights}{Numeric 1D vector (optional; default NULL).}
}
\value{
A \code{data.table} with columns \code{corrected, baseline}.
}
\details{
Wraps C++17 \code{fia::tools::weightedMeanSubtraction()} defined in \code{tools/include/fia/tools/signal.hpp}.
All spatial coordinates use (0, 0) at the upper-left corner with +x right and +y down.
}
\seealso{\code{\link{fia_list_tools}}, \code{\link{fia_workflow}}, \code{\link{fia_inspect}}}
