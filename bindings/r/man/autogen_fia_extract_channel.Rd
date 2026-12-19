% Auto-generated from tools/include/fia/tools/color.hpp by tools/autogen_rfia.py
\encoding{UTF-8}
\name{fia_extract_channel}
\alias{fia_extract_channel}
\title{Extract a single float32 channel (0..255 scale for R/G/B/Luma; raw ratio for G/R and R/G) in...}
\description{
Extract a single float32 channel (0..255 scale for R/G/B/Luma; raw ratio for G/R and R/G) in a single fused pass with optional ROI crop and 90-degree clockwise rotation (0, 90, 180, 270).
}
\usage{
fia_extract_channel(src, mode = "green", roi = NULL, rotate_cw_deg = 0)
}
\arguments{
  \item{src}{A \code{fia_image} (1-channel mono or 3/4-channel RGB/RGBA).}
  \item{mode}{Channel extraction mode: red, green, blue, luma, green_over_red, or red_over_green (Character string (ChannelMode). One of: \code{"red", "green", "blue", "luma", "green_over_red", "red_over_green"}. Default: \code{"green"}.)}
  \item{roi}{Rectangle \code{c(x, y, width, height)} or \code{list(x, y, width, height)} (optional; default NULL).}
  \item{rotate_cw_deg}{Clockwise rotation angle in degrees (0, 90, 180, or 270) (Integer scalar. Default: 0.)}
}
\value{
A 1-channel \code{fia_image} (float32 stored on the C++ heap).
}
\details{
Wraps C++17 \code{fia::tools::extractChannel()} defined in \code{tools/include/fia/tools/color.hpp}.
All spatial coordinates use (0, 0) at the upper-left corner with +x right and +y down.
}
\seealso{\code{\link{fia_list_tools}}, \code{\link{fia_workflow}}, \code{\link{fia_inspect}}}
