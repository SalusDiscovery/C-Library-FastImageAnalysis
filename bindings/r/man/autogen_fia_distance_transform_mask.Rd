% Auto-generated from tools/include/fia/tools/morphology.hpp by tools/autogen_rfia.py
\encoding{UTF-8}
\name{fia_distance_transform_mask}
\alias{fia_distance_transform_mask}
\title{Exact O(W * H) 2D Euclidean distance to nearest background pixel (Felzenszwalb-Huttenlocher)}
\description{
Exact O(W * H) 2D Euclidean distance to nearest background pixel (Felzenszwalb-Huttenlocher).
}
\usage{
fia_distance_transform_mask(mask)
}
\arguments{
  \item{mask}{A binary \code{fia_mask} object.}
}
\value{
A 1-channel \code{fia_image} (float32 stored on the C++ heap).
}
\details{
Wraps C++17 \code{fia::tools::distanceTransformMask()} defined in \code{tools/include/fia/tools/morphology.hpp}.
All spatial coordinates use (0, 0) at the upper-left corner with +x right and +y down.
}
\seealso{\code{\link{fia_list_tools}}, \code{\link{fia_workflow}}, \code{\link{fia_inspect}}}
