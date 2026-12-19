% Auto-generated from tools/include/fia/tools/signal.hpp by tools/autogen_rfia.py
\encoding{UTF-8}
\name{fia_signal_outliers_esd}
\alias{fia_signal_outliers_esd}
\title{Iterative one-sided upper Rosner Generalized ESD test on non-negative discrepancy values `vals`}
\description{
Iterative one-sided upper Rosner Generalized ESD test on non-negative discrepancy values `vals`. `confidence` is 1 - alpha (e.g., 0.95 or 0.99); 0 disables culling cleanly. `min_rel_scale` floors the sample SD at min_rel_scale * median(vals) to avoid false culling on ultra-clean low-variance benches.
}
\usage{
fia_signal_outliers_esd(vals, confidence = 0.99, max_outliers = 0, min_rel_scale = 0.15)
}
\arguments{
  \item{vals}{Numeric 1D vector.}
  \item{confidence}{Confidence level 1 - alpha (e.g. 0.99; 0 disables outlier culling) (Numeric scalar. Default: 0.99.) Range: \code{[0, 1)}.}
  \item{max_outliers}{Maximum number of upper outliers to test (0 auto-caps at floor((n - 3)/2)) (Integer scalar. Default: 0.) Range: \code{>= 0; slider ..50}.}
  \item{min_rel_scale}{Floor on sample SD as a fraction of median(vals) to prevent false culling (Numeric scalar. Default: 0.15.) Range: \code{>= 0; slider ..1}.}
}
\value{
A \code{data.table} with columns \code{is_outlier}. Metadata via \code{fia_meta()}: \code{outlier_count}.
}
\details{
Wraps C++17 \code{fia::tools::detectUpperOutliersESD()} defined in \code{tools/include/fia/tools/signal.hpp}.
All spatial coordinates use (0, 0) at the upper-left corner with +x right and +y down.
}
\seealso{\code{\link{fia_list_tools}}, \code{\link{fia_workflow}}, \code{\link{fia_inspect}}}
