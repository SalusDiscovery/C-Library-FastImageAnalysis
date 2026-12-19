% Auto-generated from tools/include/fia/tools/signal.hpp by tools/autogen_rfia.py
\encoding{UTF-8}
\name{fia_signal_auc}
\alias{fia_signal_auc}
\title{Trapezoidal Area Under Curve over x[idx_start..idx_end], y[idx_start..idx_end] (inclusive)}
\description{
Trapezoidal Area Under Curve over x[idx_start..idx_end], y[idx_start..idx_end] (inclusive). If x is empty, assumes unit spacing (dx = 1).
}
\usage{
fia_signal_auc(x, y, idx_start, idx_end)
}
\arguments{
  \item{x}{Numeric 1D vector.}
  \item{y}{Numeric 1D vector.}
  \item{idx_start}{Starting sample index for integration (inclusive) (Integer scalar.)}
  \item{idx_end}{Ending sample index for integration (inclusive) (Integer scalar.)}
}
\value{
Numeric scalar.
}
\details{
Wraps C++17 \code{fia::tools::trapezoidAUC()} defined in \code{tools/include/fia/tools/signal.hpp}.
All spatial coordinates use (0, 0) at the upper-left corner with +x right and +y down.
}
\seealso{\code{\link{fia_list_tools}}, \code{\link{fia_workflow}}, \code{\link{fia_inspect}}}
