% Auto-generated from tools/include/fia/tools/signal.hpp by tools/autogen_rfia.py
\encoding{UTF-8}
\name{fia_signal_weighted_bg}
\alias{fia_signal_weighted_bg}
\title{Outlier-downweighted scalar background estimator (matches .Rprofile::getWeightedBG)}
\description{
Outlier-downweighted scalar background estimator (matches .Rprofile::getWeightedBG).
}
\usage{
fia_signal_weighted_bg(x, opts = NULL)
}
\arguments{
  \item{x}{Numeric 1D vector.}
  \item{opts}{Named R \code{list} (or JSON string) overriding default \code{WeightedBGOptions} fields; see Details.}
}
\value{
Numeric scalar.
}
\details{
Wraps C++17 \code{fia::tools::getWeightedBG()} defined in \code{tools/include/fia/tools/signal.hpp}.
All spatial coordinates use (0, 0) at the upper-left corner with +x right and +y down.
\subsection{Options for \code{WeightedBGOptions}}{
\itemize{
  \item \code{use_median_center}: default=FALSE; false = mean/weighted mean, true = median/weighted median
  \item \code{use_mad_scale}: default=TRUE; true = MAD, false = sample SD
  \item \code{weight_mode}: one of: "d_norm", "inverse_rank"; default="d_norm"; Weighting kernel: d_norm (Gaussian) or inverse_rank
  \item \code{bg_type}: one of: "lower", "middle", "upper"; default="lower"; Target baseline region: lower, middle, or upper tail
  \item \code{sd_adj}: default=1.0; Scale adjustment multiplier for outlier downweighting; range: > 0; slider ..10
}
}
}
\seealso{\code{\link{fia_list_tools}}, \code{\link{fia_workflow}}, \code{\link{fia_inspect}}}
