% Auto-generated from tools/include/fia/tools/morphology.hpp by tools/autogen_rfia.py
\encoding{UTF-8}
\name{fia_labels_to_mask}
\alias{fia_labels_to_mask}
\title{Convert a LabelImageI32 to a MaskU8 (label_id <= 0 selects all foreground labels > 0)}
\description{
Convert a LabelImageI32 to a MaskU8 (label_id <= 0 selects all foreground labels > 0).
}
\usage{
fia_labels_to_mask(labels, label_id = 0)
}
\arguments{
  \item{labels}{An integer \code{fia_labels} label image.}
  \item{label_id}{Integer scalar. Default: 0.}
}
\value{
A binary \code{fia_mask} (0/1 uint8 stored on the C++ heap).
}
\details{
Wraps C++17 \code{fia::tools::labelsToMask()} defined in \code{tools/include/fia/tools/morphology.hpp}.
All spatial coordinates use (0, 0) at the upper-left corner with +x right and +y down.
}
\seealso{\code{\link{fia_list_tools}}, \code{\link{fia_workflow}}, \code{\link{fia_inspect}}}
