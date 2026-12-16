% Auto-generated from tools/include/fia/tools/snap_engine.hpp by tools/autogen_rfia.py
\encoding{UTF-8}
\name{fia_sample_field_grad_rect}
\alias{fia_sample_field_grad_rect}
\title{Homography-aware 2D gradient vector in rectified space (unit-scaled to intensity-per-image-p...}
\description{
Homography-aware 2D gradient vector in rectified space (unit-scaled to intensity-per-image-pixel).
}
\usage{
fia_sample_field_grad_rect(field, p_rect, H = NULL)
}
\arguments{
  \item{field}{A precomputed \code{fia_grad_field} handle from \code{fia_compute_gradient_field_2d()}.}
  \item{p_rect}{Point coordinates \code{c(x, y)} or \code{list(x = ..., y = ...)} in (0, 0) upper-left pixel space.}
  \item{H}{A \code{fia_homography} 3x3 projective transform handle (optional; default NULL).}
}
\value{
Named numeric vector \code{c(x = ..., y = ...)}.
}
\details{
Wraps C++17 \code{fia::tools::sampleFieldGradRect()} defined in \code{tools/include/fia/tools/snap_engine.hpp}.
All spatial coordinates use (0, 0) at the upper-left corner with +x right and +y down.
}
\seealso{\code{\link{fia_list_tools}}, \code{\link{fia_workflow}}, \code{\link{fia_inspect}}}
