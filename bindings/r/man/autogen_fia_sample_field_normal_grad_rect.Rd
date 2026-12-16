% Auto-generated from tools/include/fia/tools/snap_engine.hpp by tools/autogen_rfia.py
\encoding{UTF-8}
\name{fia_sample_field_normal_grad_rect}
\alias{fia_sample_field_normal_grad_rect}
\title{Homography-aware sampling on GradientField2D: Returns directional derivative along `unit_nor...}
\description{
Homography-aware sampling on GradientField2D: Returns directional derivative along `unit_normal_rect` in intensity-per-image-pixel units.
}
\usage{
fia_sample_field_normal_grad_rect(field, p_rect, unit_normal_rect, H = NULL)
}
\arguments{
  \item{field}{A precomputed \code{fia_grad_field} handle from \code{fia_compute_gradient_field_2d()}.}
  \item{p_rect}{Point coordinates \code{c(x, y)} or \code{list(x = ..., y = ...)} in (0, 0) upper-left pixel space.}
  \item{unit_normal_rect}{Point coordinates \code{c(x, y)} or \code{list(x = ..., y = ...)} in (0, 0) upper-left pixel space.}
  \item{H}{A \code{fia_homography} 3x3 projective transform handle (optional; default NULL).}
}
\value{
Numeric scalar.
}
\details{
Wraps C++17 \code{fia::tools::sampleFieldNormalGradRect()} defined in \code{tools/include/fia/tools/snap_engine.hpp}.
All spatial coordinates use (0, 0) at the upper-left corner with +x right and +y down.
}
\seealso{\code{\link{fia_list_tools}}, \code{\link{fia_workflow}}, \code{\link{fia_inspect}}}
