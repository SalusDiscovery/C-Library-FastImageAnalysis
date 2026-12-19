% Auto-generated from tools/include/fia/tools/signal.hpp by tools/autogen_rfia.py
\encoding{UTF-8}
\name{fia_signal_baseline_als}
\alias{fia_signal_baseline_als}
\title{Exact O(N) Asymmetric Least Squares (Eilers & Boelens) baseline estimation using a dedicated...}
\description{
Exact O(N) Asymmetric Least Squares (Eilers & Boelens) baseline estimation using a dedicated SPD Pentadiagonal Cholesky (LDL^T) solver for (W + lambda * D^T D) z = W x. Note: `lambda` is linear (matching Python jbase.baselineALS). For R baseline::baseline.als compatibility where R takes log10(lambda), pass `std::pow(10.0, r_lambda)`.
}
\usage{
fia_signal_baseline_als(x, lambda, p = 0.002, max_iter = 30, presmooth_w = 0.0, postsmooth_w = 0.0)
}
\arguments{
  \item{x}{Numeric 1D vector.}
  \item{lambda}{Second-derivative smoothness penalty (larger = stiffer, flatter baseline; typically 1e3..1e6) (Numeric scalar.) Range: \code{> 0; slider ..1000000}.}
  \item{p}{Asymmetry weight in (0, 1) for positive residuals (small p ~ 0.001..0.05 hugs below peaks) (Numeric scalar. Default: 0.002.) Range: \code{(0, 1)}.}
  \item{max_iter}{Maximum IRLS iterations (exits early once weights converge) (Integer scalar. Default: 30.) Range: \code{>= 1; slider ..200}.}
  \item{presmooth_w}{Optional Gaussian pre-smoothing width before baseline fitting (0 disables) (Numeric scalar. Default: 0.0.) Range: \code{>= 0; slider ..50}.}
  \item{postsmooth_w}{Optional Gaussian smoothing width applied to corrected signal (0 disables) (Numeric scalar. Default: 0.0.) Range: \code{>= 0; slider ..50}.}
}
\value{
A \code{data.table} with columns \code{baseline, corrected, smoothed, weights}. Metadata via \code{fia_meta()}: \code{iterations}.
}
\details{
Wraps C++17 \code{fia::tools::baselineALS()} defined in \code{tools/include/fia/tools/signal.hpp}.
All spatial coordinates use (0, 0) at the upper-left corner with +x right and +y down.
}
\seealso{\code{\link{fia_list_tools}}, \code{\link{fia_workflow}}, \code{\link{fia_inspect}}}
