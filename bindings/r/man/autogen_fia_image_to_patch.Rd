% Auto-generated from tools/include/fia/tools/geometry.hpp by tools/autogen_rfia.py
\encoding{UTF-8}
\name{fia_image_to_patch}
\alias{fia_image_to_patch}
\title{Inverse transform: source image pixel coordinates -> canonical oriented patch coordinates}
\description{
Inverse transform: source image pixel coordinates -> canonical oriented patch coordinates.
}
\usage{
fia_image_to_patch(p_img, center, angle_deg, patch_w, patch_h, src_step_x = 1.0, src_step_y = 1.0)
}
\arguments{
  \item{p_img}{Point coordinates \code{c(x, y)} or \code{list(x = ..., y = ...)} in (0, 0) upper-left pixel space.}
  \item{center}{Point coordinates \code{c(x, y)} or \code{list(x = ..., y = ...)} in (0, 0) upper-left pixel space.}
  \item{angle_deg}{Patch rotation angle in degrees (clockwise from +x) (Numeric scalar.)}
  \item{patch_w}{Patch width in pixels (Integer scalar.)}
  \item{patch_h}{Patch height in pixels (Integer scalar.)}
  \item{src_step_x}{Source pixels per patch column (Numeric scalar. Default: 1.0.)}
  \item{src_step_y}{Source pixels per patch row (Numeric scalar. Default: 1.0.)}
}
\value{
Named numeric vector \code{c(x = ..., y = ...)}.
}
\details{
Wraps C++17 \code{fia::tools::imageToPatch()} defined in \code{tools/include/fia/tools/geometry.hpp}.
All spatial coordinates use (0, 0) at the upper-left corner with +x right and +y down.
}
\seealso{\code{\link{fia_list_tools}}, \code{\link{fia_workflow}}, \code{\link{fia_inspect}}}
