% Auto-generated from tools/include/fia/tools/signal.hpp by tools/autogen_rfia.py
\encoding{UTF-8}
\name{fia_signal_student_t_quantile}
\alias{fia_signal_student_t_quantile}
\title{Upper-tail Student's-t quantile t_\{1 - p_upper, df\} via 1 KB exact table + log-p interpolation}
\description{
Upper-tail Student's-t quantile t_\{1 - p_upper, df\} via 1 KB exact table + log-p interpolation. Accurate to <0.2\% across df >= 1 and p_upper in [0.0001, 0.10].
}
\usage{
fia_signal_student_t_quantile(p_upper, df)
}
\arguments{
  \item{p_upper}{Upper-tail probability in (0, 0.5) (Numeric scalar.) Range: \code{(0, 0.5)}.}
  \item{df}{Degrees of freedom (>= 1) (Integer scalar.) Range: \code{>= 1; slider ..1000}.}
}
\value{
Numeric scalar.
}
\details{
Wraps C++17 \code{fia::tools::studentTQuantile()} defined in \code{tools/include/fia/tools/signal.hpp}.
All spatial coordinates use (0, 0) at the upper-left corner with +x right and +y down.
}
\seealso{\code{\link{fia_list_tools}}, \code{\link{fia_workflow}}, \code{\link{fia_inspect}}}
