% Auto-generated from tools/include/fia/tools/color_calib.hpp by tools/autogen_rfia.py
\encoding{UTF-8}
\name{fia_srgb_byte_to_linear01}
\alias{fia_srgb_byte_to_linear01}
\title{Convenience wrapper for 8-bit [0..255] encoded channel -> linear [0..1]}
\description{
Convenience wrapper for 8-bit [0..255] encoded channel -> linear [0..1].
}
\usage{
fia_srgb_byte_to_linear01(y_255)
}
\arguments{
  \item{y_255}{Numeric scalar.}
}
\value{
Numeric scalar.
}
\details{
Wraps C++17 \code{fia::tools::srgbByteToLinear01()} defined in \code{tools/include/fia/tools/color_calib.hpp}.
All spatial coordinates use (0, 0) at the upper-left corner with +x right and +y down.
}
\seealso{\code{\link{fia_list_tools}}, \code{\link{fia_workflow}}, \code{\link{fia_inspect}}}
