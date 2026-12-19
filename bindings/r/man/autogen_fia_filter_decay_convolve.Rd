% Auto-generated from tools/include/fia/tools/background.hpp by tools/autogen_rfia.py
\encoding{UTF-8}
\name{fia_filter_decay_convolve}
\alias{fia_filter_decay_convolve}
\title{Power-law radial decay kernel K(r) = 1 / (1 + (r / radius)^power) convolved via 2D FFT with ...}
\description{
Power-law radial decay kernel K(r) = 1 / (1 + (r / radius)^power) convolved via 2D FFT with power-of-2 edge-replicated padding (exact port of JEX_ImageFilters.getDecayKernel + convolve).
}
\usage{
fia_filter_decay_convolve(img, radius = 5.0, power = 3.5)
}
\arguments{
  \item{img}{A 1-channel \code{fia_image} (e.g., \code{img$g}).}
  \item{radius}{Half-weight decay radius R in px where K(R) = 0.5 (Numeric scalar. Default: 5.0.) Range: \code{> 0; slider ..50}.}
  \item{power}{Radial falloff exponent p in 1 / (1 + (r / R)^p) (Numeric scalar. Default: 3.5.) Range: \code{> 0; slider ..10}.}
}
\value{
A 1-channel \code{fia_image} (float32 stored on the C++ heap).
}
\details{
Wraps C++17 \code{fia::tools::decayKernelConvolve()} defined in \code{tools/include/fia/tools/background.hpp}.
All spatial coordinates use (0, 0) at the upper-left corner with +x right and +y down.
}
\seealso{\code{\link{fia_list_tools}}, \code{\link{fia_workflow}}, \code{\link{fia_inspect}}}
