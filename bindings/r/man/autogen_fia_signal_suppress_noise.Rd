% Auto-generated from tools/include/fia/tools/signal.hpp by tools/autogen_rfia.py
\encoding{UTF-8}
\name{fia_signal_suppress_noise}
\alias{fia_signal_suppress_noise}
\title{Nonlinear noise suppression matching jbase.suppressNoise / .Rprofile::suppressNoise}
\description{
Nonlinear noise suppression matching jbase.suppressNoise / .Rprofile::suppressNoise.
}
\usage{
fia_signal_suppress_noise(x, median_window = 1, noise_level = 1.0, suppression_factor = 1.0)
}
\arguments{
  \item{x}{Numeric 1D vector.}
  \item{median_window}{Pre-smoothing rolling median window length in samples (1 disables) (Integer scalar. Default: 1.) Range: \code{>= 1; slider ..51}.}
  \item{noise_level}{Reference noise floor amplitude below which signal is attenuated (Numeric scalar. Default: 1.0.) Range: \code{> 0; slider ..100}.}
  \item{suppression_factor}{Steepness exponent controlling how strongly values below noise_level are suppressed (Numeric scalar. Default: 1.0.) Range: \code{>= 0; slider ..10}.}
}
\value{
Numeric vector.
}
\details{
Wraps C++17 \code{fia::tools::suppressNoise()} defined in \code{tools/include/fia/tools/signal.hpp}.
All spatial coordinates use (0, 0) at the upper-left corner with +x right and +y down.
}
\seealso{\code{\link{fia_list_tools}}, \code{\link{fia_workflow}}, \code{\link{fia_inspect}}}
