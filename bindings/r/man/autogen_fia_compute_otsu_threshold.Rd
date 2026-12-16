% Auto-generated from tools/include/fia/tools/filter.hpp by tools/autogen_rfia.py
\encoding{UTF-8}
\name{fia_compute_otsu_threshold}
\alias{fia_compute_otsu_threshold}
\title{Compute global Otsu threshold over [min_val, max_val] with `bins` histogram buckets}
\description{
Compute global Otsu threshold over [min_val, max_val] with `bins` histogram buckets.
}
\usage{
fia_compute_otsu_threshold(img, min_val = 0.0, max_val = 255.0, bins = 256)
}
\arguments{
  \item{img}{A 1-channel \code{fia_image} (e.g., \code{img$g}).}
  \item{min_val}{Numeric scalar. Default: 0.0.}
  \item{max_val}{Numeric scalar. Default: 255.0.}
  \item{bins}{Integer scalar. Default: 256.}
}
\value{
Numeric scalar.
}
\details{
Wraps C++17 \code{fia::tools::computeOtsuThreshold()} defined in \code{tools/include/fia/tools/filter.hpp}.
All spatial coordinates use (0, 0) at the upper-left corner with +x right and +y down.
}
\seealso{\code{\link{fia_list_tools}}, \code{\link{fia_workflow}}, \code{\link{fia_inspect}}}
