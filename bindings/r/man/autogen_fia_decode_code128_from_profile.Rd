% Auto-generated from tools/include/fia/tools/color_calib.hpp by tools/autogen_rfia.py
\encoding{UTF-8}
\name{fia_decode_code128_from_profile}
\alias{fia_decode_code128_from_profile}
\title{Decode an ISO/IEC 15417 1D Code 128 (B/C) barcode from a 1D super-sampled luma profile (blac...}
\description{
Decode an ISO/IEC 15417 1D Code 128 (B/C) barcode from a 1D super-sampled luma profile (black bars on light/gray background). Verifies exact Stop pattern & Modulo-103 checksum; returns "" on blank/non-barcode profiles (zero false positives).
}
\usage{
fia_decode_code128_from_profile(luma_profile)
}
\arguments{
  \item{luma_profile}{Numeric 1D vector.}
}
\value{
Character string.
}
\details{
Wraps C++17 \code{fia::tools::decodeCode128FromProfile()} defined in \code{tools/include/fia/tools/color_calib.hpp}.
All spatial coordinates use (0, 0) at the upper-left corner with +x right and +y down.
}
\seealso{\code{\link{fia_list_tools}}, \code{\link{fia_workflow}}, \code{\link{fia_inspect}}}
