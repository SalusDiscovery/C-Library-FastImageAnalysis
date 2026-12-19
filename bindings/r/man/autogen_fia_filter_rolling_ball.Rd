% Auto-generated from tools/include/fia/tools/background.hpp by tools/autogen_rfia.py
\encoding{UTF-8}
\name{fia_filter_rolling_ball}
\alias{fia_filter_rolling_ball}
\title{ImageJ-compatible Sliding Paraboloid (exact O(W*H) 2D parabolic opening) or Rolling Ball bac...}
\description{
ImageJ-compatible Sliding Paraboloid (exact O(W*H) 2D parabolic opening) or Rolling Ball background subtraction / estimation.
}
\usage{
fia_filter_rolling_ball(img, radius = 50.0, light_background = FALSE, paraboloid = TRUE, presmooth = TRUE, create_background = FALSE)
}
\arguments{
  \item{img}{A 1-channel \code{fia_image} (e.g., \code{img$g}).}
  \item{radius}{Rolling ball or sliding paraboloid radius in px (larger than foreground objects) (Numeric scalar. Default: 50.0.) Range: \code{> 0; slider ..250}.}
  \item{light_background}{TRUE for dark objects on bright background (inverts envelope direction); FALSE for bright objects on dark background (Logical scalar. Default: FALSE.)}
  \item{paraboloid}{TRUE uses exact O(W*H) sliding paraboloid; FALSE uses classic downsampled hemisphere rolling ball (Logical scalar. Default: TRUE.)}
  \item{presmooth}{Apply 3x3 mean smoothing before envelope estimation to suppress single-pixel noise dips (Logical scalar. Default: TRUE.)}
  \item{create_background}{TRUE returns the estimated background surface; FALSE returns the background-subtracted image (Logical scalar. Default: FALSE.)}
}
\value{
A 1-channel \code{fia_image} (float32 stored on the C++ heap).
}
\details{
Wraps C++17 \code{fia::tools::rollingBallBackground()} defined in \code{tools/include/fia/tools/background.hpp}.
All spatial coordinates use (0, 0) at the upper-left corner with +x right and +y down.
}
\seealso{\code{\link{fia_list_tools}}, \code{\link{fia_workflow}}, \code{\link{fia_inspect}}}
