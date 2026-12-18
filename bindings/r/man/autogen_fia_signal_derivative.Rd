% Auto-generated from tools/include/fia/tools/signal.hpp by tools/autogen_rfia.py
\encoding{UTF-8}
\name{fia_signal_derivative}
\alias{fia_signal_derivative}
\title{3-point Lagrange quadratic derivative (handles both evenly & unevenly spaced x; .Rprofile::g...}
\description{
3-point Lagrange quadratic derivative (handles both evenly & unevenly spaced x; .Rprofile::getDerivative). If x is empty, assumes unit spacing (0, 1, ..., n-1).
}
\usage{
fia_signal_derivative(y, x = NULL)
}
\arguments{
  \item{y}{Numeric 1D vector.}
  \item{x}{Numeric 1D vector (optional; default NULL).}
}
\value{
Numeric vector.
}
\details{
Wraps C++17 \code{fia::tools::derivative1D()} defined in \code{tools/include/fia/tools/signal.hpp}.
All spatial coordinates use (0, 0) at the upper-left corner with +x right and +y down.
}
\seealso{\code{\link{fia_list_tools}}, \code{\link{fia_workflow}}, \code{\link{fia_inspect}}}
