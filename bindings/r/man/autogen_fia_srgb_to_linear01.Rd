% Auto-generated from tools/include/fia/tools/color_calib.hpp by tools/autogen_rfia.py
\encoding{UTF-8}
\name{fia_srgb_to_linear01}
\alias{fia_srgb_to_linear01}
\title{Exact IEC 61966-2-1 sRGB EOTF (encoded [0..1] -> linear [0..1])}
\description{
Exact IEC 61966-2-1 sRGB EOTF (encoded [0..1] -> linear [0..1]).
}
\usage{
fia_srgb_to_linear01(y_01)
}
\arguments{
  \item{y_01}{Numeric scalar.}
}
\value{
Numeric scalar.
}
\details{
Wraps C++17 \code{fia::tools::srgbToLinear01()} defined in \code{tools/include/fia/tools/color_calib.hpp}.
All spatial coordinates use (0, 0) at the upper-left corner with +x right and +y down.
}
\seealso{\code{\link{fia_list_tools}}, \code{\link{fia_workflow}}, \code{\link{fia_inspect}}}
