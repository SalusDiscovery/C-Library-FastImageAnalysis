library(shiny)
library(tidyverse)
library(reticulate)
use_virtualenv(virtualenv=file.path(getwd(), '.venv'))
reticulate::source_python(file.path(getwd(), 'Gen4_ImageAnalysis.py'))

sourceGitHubFile <- function(user, repo, branch, file){
	require(curl)
	destfile <- tempfile()
	fileToGet <- paste0('https://raw.githubusercontent.com/', user, '/', repo, '/', branch, '/', file)
	curl_download(url=fileToGet, destfile)
	source(destfile)
}
sourceGitHubFile('jaywarrick','R-General','master','.Rprofile')
# source('/Users/jaywarrick/Documents/GitHub/R-General/.Rprofile')



# library(imager)
# testImage <- load.image('/Users/jaywarrick/Documents/Engineering/VFA Image Analysis/Experiments/3.3.22 Cyto bead comparison/20 mL 50 pg.mL.jpg')
# testImage <- load.image('/Users/jaywarrick/Pictures/DinoLite/20220404_140152139.png')

## inputs module ---------------------------------------------------------------
setupInput<-function(id){
	ns<-NS(id)
	tagList(
		sliderInput(ns("scale"), "Scale:",
				  min = 0.0625,  max = 1, value = 0.25, step=0.0625, ticks=FALSE),
		textInput(ns('camera.width'), label='Camera Width [px]', value='2560'),
		textInput(ns('camera.height'), label='Camera Height [px]', value='1920'),
		textInput(ns('timelapseN'), label='Number of Frames', value='1'),
		textInput(ns('timelapseDT'), label='Time Between Frames [s]', value='10')
		# checkboxInput(ns("print"),"Bin Print")
		#### Add input for camera resolution
	)
}

setupUI<-function(id){
	ns<-NS(id)
	tagList(tableOutput(ns("inputs")))
}

setup<-function(input,output,session){
	# How to display all input values in a table
	# output$inputs<-renderTable({
	# 	as.data.frame(
	# 		reactiveValuesToList(input)
	# 	)
	# })
	output$scale<-renderText({
		# req(input$print)
		paste0("Scale: ",input$scale)
	})

	return(input)
}

myModuleUI <- function(id, height = "400px")
{
	ns <- NS(id)
	r2d3::d3Output(ns("myModuleServer"), height = height)
}

myModuleServer <- function(input, output, session, setup)
{

	# if (is.null(output_height)) {
	# 	output_height <- output_width
	# }
	photo_send_loc <- session$ns("module_message")
	photo_recieved_loc <- session$ns("photo_recieved")

	output$myModuleServer <- r2d3::renderD3({
		req(as.numeric(setup$camera.width))
		req(as.numeric(setup$camera.height))
		req(setup$scale)
		r2d3::r2d3(file.path(getwd(), "main.js"),
				 data = NULL, container = "div", dependencies = "d3-jetpack",
				 options = list(shiny_message_loc = photo_send_loc,
				 			shiny_ready_loc = photo_recieved_loc,
				 			output_size = list(width = as.integer(as.numeric(setup$camera.width)*setup$scale), height = as.integer(as.numeric(setup$camera.height)*setup$scale)),
				 			timelapseN = as.integer(as.numeric(setup$timelapseN)),
				 			timelapseDT = as.integer(as.numeric(setup$timelapseDT))))
	})

	shiny::reactive({
		shiny::req(input$module_message)
		sent_image <- input$module_message %>% gsub("data:image/png;base64,",
										   "", ., fixed = TRUE) %>% gsub(" ", "+", ., fixed = TRUE) %>%
			base64enc::base64decode() %>% png::readPNG()
		session$sendCustomMessage(photo_recieved_loc, "yay!")
		grDevices::as.raster(sent_image[, , -4])
	})
}

ui <- fluidPage(
	# includeCSS("www/flipVideo.css"),
	sidebarLayout(sidebarPanel(
		setupInput("basic"),
		setupUI("basic"),
		tableOutput('myTable'),
		downloadLink("downloadData", "Download"),
		actionButton("clear", "Clear"),
		br(),
		hr(),
		selectInput('channel', label='Channel', choices=c(1,2,3), selected=2),
		textInput('stripeWidth', label='Stripe Width [px]', value='125'),
		textInput('stripeSep', label='Stripe Separation [px]', value='785'),
		textInput('ny', label='Kernel Height Multiplier', value='1'),
		textInput('bg_lambda', label='BG Sub. Lambda (ball radius, 5-8)', value='5.5'),
		textInput('bg_p', label='BG Sub. p (stiffness, 2-6)', value='4'),
		textInput('bg_win', label='BG Sub. Width', value='1.5'),
		textInput('profileWidth', label='Profile Width [px]', value='125'),
		textInput('guessX', label='Ctrl X Loc. [0-1]', value='0.4'),
		textInput('guessY', label='Ctrl Y Loc [0-1]', value='0.5'),
		textInput('minSpacing', label='Peak spacing parameter [0.02-0.2]', value='0.1'),
		selectInput('method', label='Profile Calc.', choices=c('mean','quantile'), selected='mean'),
		textInput('quantile', label='Quantile', value='0.5'),
		width=5
	),
	mainPanel(
		textInput('note', label='Note', value=''),
		myModuleUI("myCamera", height = '10%'),
		br(),
		imageOutput("snapshot", height='400px'),
		plotOutput('plot2', height='600px'),
		imageOutput("snapshot2", height='400px'),
		plotOutput('plot1', height='600px'),
		width=7
	))
)

server <- function(input, output) {

	scale <- callModule(setup,"basic")

	#server side call of the drawr module
	myCamera <- callModule(
		myModuleServer, "myCamera", scale)

	# logic for what happens after a user has drawn their values.
	rv <- reactiveValues(photo=NULL, photos=list(), results=data.table(Note=character(0), Channel=character(0), T.peak=numeric(0), C.peak=numeric(0), Ratio.peak=numeric(0), x=numeric(0), y=numeric(0)))

	observeEvent(myCamera(), {
		rv$photo <- t(matrix(col2rgb(myCamera())[as.integer(input$channel),], nrow=as.integer(as.numeric(scale$camera.width)*scale$scale))) # Need to use width for nrow because it is transposed
	})

	calcs <- reactive({
		req(rv$photo)
		isolate(rv$photos[paste(length(rv$photos)+1)] <- list(rv$photo))
		temp2 <- rv$photo
		# temp2 <- t(testImage[,,,as.integer(input$channel)]*255)
		# temp2 <- py$j$resizeIm(temp2, scale=scale$scale)
		## FLIPLR temp2 <- t(apply(temp2,1,rev)) # Flip the image L to R to match view in browser
		dims <- dim(temp2)
		profile <- getLineProfile(gray=temp2, guessX=as.numeric(input$guessX), guessY=as.numeric(input$guessY), minSpacing=as.numeric(input$minSpacing), stripeWidth=as.numeric(input$stripeWidth)*isolate(scale$scale), ny=as.numeric(input$ny), profile_width=as.numeric(input$profileWidth)*isolate(scale$scale), method=input$method, q=as.numeric(input$quantile))
		x0 <- as.numeric(profile$x1)
		y0 <- as.numeric(profile$y1)
		x <- as.numeric(profile$signal[[1]])
		z <- as.numeric(profile$signal[[3]])
		daMethod <- profile$signal[[5]]
		z <- adjustIntensity(z, 0, 255, 255, 0)

		# baseline params
		lambda <- as.numeric(input$bg_lambda)*sqrt(isolate(scale$scale))
		p <- 10^(-1*as.numeric(input$bg_p))
		presmooth.sd <- (as.numeric(input$stripeWidth)/5)*isolate(scale$scale)

		# quantification smooth params
		win.width <- as.numeric(input$stripeWidth)*isolate(scale$scale)/4

		# offsets
		scaled.stripeSep <- as.numeric(input$stripeSep)*isolate(scale$scale)
		scaled.stripeWidth <- as.numeric(input$stripeWidth)*isolate(scale$scale)

		z2 <- calculate.baseline(z, lambda=lambda, p=p, maxit=30, presmooth.sd=presmooth.sd, postsmooth.sd=NULL)
		z2$sig.rel <- adjustIntensity(z2$x.smooth, oldMin=z2$bg, oldMax=255, newMin=0, newMax=255)
		z3 <- roll.gaussian(z2$sig.rel, win.width=win.width)

		# test.2 <- max(z3[abs(x-(x0+scaled.stripeSep)) < scaled.stripeWidth])
		# ctrl.2 <- max(z3[abs(x-x0) < scaled.stripeWidth])

		invisible(z4 <- calculate.baseline(z2$sig.rel[abs(x-x0) < as.numeric(input$bg_win)*scaled.stripeWidth], lambda = lambda, p=p, maxit=30, presmooth.sd = presmooth.sd, postsmooth.sd=NULL))
		z4$x <- x[abs(x-x0) < as.numeric(input$bg_win)*scaled.stripeWidth]

		invisible(z5 <- calculate.baseline(z2$sig.rel[abs(x-(x0+scaled.stripeSep)) < as.numeric(input$bg_win)*scaled.stripeWidth], lambda = lambda, p=p, maxit=30, presmooth.sd = presmooth.sd, postsmooth.sd=NULL))
		z5$x <- x[abs(x-(x0+scaled.stripeSep)) < as.numeric(input$bg_win)*scaled.stripeWidth]

		ctrl.2.i <- which.max(z3[x %in% z4$x])
		test.2.i <- which.max(z3[x %in% z5$x])
		ctrl.2.x <- z4$x[ctrl.2.i]
		test.2.x <- z5$x[test.2.i]
		ctrl.2.hi <- z3[ctrl.2.x]
		ctrl.2.lo <- z4$bg[ctrl.2.i]
		test.2.hi <- z3[test.2.x]
		test.2.lo <- z5$bg[test.2.i]
		ctrl.2 <- ctrl.2.hi-ctrl.2.lo
		test.2 <- test.2.hi-test.2.lo

		rv$results <- rbindlist(list(isolate(rv$results), data.table(Note=isolate(as.character(input$note)), Channel=as.character(input$channel), T.peak=test.2, C.peak=ctrl.2, Ratio.peak=test.2/ctrl.2, x=x0, y=y0)))

		list(x0=x0, y0=y0, x=x, z=z, z2=z2, z3=z3, z4=z4, z5=z5, dims=dims, profile=profile, ctrl.2.x=ctrl.2.x, ctrl.2.hi=ctrl.2.hi, ctrl.2.lo=ctrl.2.lo, ctrl.2=ctrl.2, test.2.x=test.2.x, test.2.hi=test.2.hi, test.2.lo=test.2.lo, test.2=test.2, temp2=temp2, scaled.stripeSep=scaled.stripeSep, scaled.stripeWidth=scaled.stripeWidth, daMethod=daMethod)
	})

	observeEvent(input$clear, {
		req(rv$results)
		rv$results <- data.table(Note=character(0), Channel=character(0), T.peak=numeric(0), C.peak=numeric(0), Ratio.peak=numeric(0), x=numeric(0), y=numeric(0))
		isolate(rv$photos <- list())
	})

	# profile <- getLineProfile(t(matrix(col2rgb(photo)[1,], nrow=as.integer(as.numeric(scale$camera.width)*scale$scale))))
	# profile <- getLineProfile(t(matrix(col2rgb(photo)[1,], nrow=as.integer(as.numeric(scale$camera.width)))))
	# print(profile) #print to console for inspection
	output$snapshot <- renderPlot({
		req(rv$photo)

		# plot(as.raster(profile$labels/(range(profile$labels)[2]+1)))
		# plot(as.raster(profile$labels>0))
		par(mar=c(0,0,0,0))
		plot(as.raster(calcs()$temp2/255))
		lines(x=c(0, calcs()$profile$x2), y=(nrow(calcs()$temp2)-c(calcs()$profile$y1, calcs()$profile$y2))+calcs()$profile$width/2, col='red', lty=2)
		lines(x=c(0, calcs()$profile$x2), y=(nrow(calcs()$temp2)-c(calcs()$profile$y1, calcs()$profile$y2)), col='red')
		lines(x=c(0, calcs()$profile$x2), y=(nrow(calcs()$temp2)-c(calcs()$profile$y1, calcs()$profile$y2))-calcs()$profile$width/2, col='red', lty=2)
		abline(v=calcs()$profile$x1, lty=1, col='red')
		abline(v=calcs()$profile$x1+as.numeric(input$stripeSep)*isolate(scale$scale), lty=1, col='red')
	})
	output$snapshot2 <- renderPlot({
		req(rv$photo)

		# plot(as.raster(profile$labels/(range(profile$labels)[2]+1)))
		# plot(as.raster(profile$labels>0))
		par(mar=c(0,0,0,0))
		plot(as.raster(calcs()$profile$blur/max(calcs()$profile$blur)))
		lines(x=c(0, calcs()$profile$x2), y=(nrow(calcs()$temp2)-c(calcs()$profile$y1, calcs()$profile$y2))+calcs()$profile$width/2, col='red', lty=2)
		lines(x=c(0, calcs()$profile$x2), y=(nrow(calcs()$temp2)-c(calcs()$profile$y1, calcs()$profile$y2)), col='red')
		lines(x=c(0, calcs()$profile$x2), y=(nrow(calcs()$temp2)-c(calcs()$profile$y1, calcs()$profile$y2))-calcs()$profile$width/2, col='red', lty=2)
		abline(v=calcs()$profile$x1, lty=1, col='red')
		abline(v=calcs()$profile$x1+as.numeric(input$stripeSep)*isolate(scale$scale), lty=1, col='red')
	})
	output$plot1 <- renderPlot({
		req(rv$photo)
		req(calcs()$x)
		par(mar=c(6,6,1,1), mgp=c(4,1,0))
		plot(calcs()$x, calcs()$z, type='l', cex.lab=1.8, cex.axis=1.8, las=1, ylab='Signal [au]', xlab='x Location [pixels]')
		lines(calcs()$x, calcs()$z2$bg, type='l')
		abline(v=c(calcs()$x0, calcs()$x0+as.numeric(input$stripeSep)*isolate(scale$scale)))
	})
	output$plot2 <- renderPlot({
		req(rv$photo)
		req(calcs()$x)
		par(mar=c(6,6,1,1), mgp=c(4,1,0))
		plot(calcs()$x, calcs()$z2$sig.rel, type='l', cex.lab=1.8, cex.axis=1.8, las=1, ylab='Signal [au]', xlab='x Location [pixels]')

		lines(calcs()$z4$x, calcs()$z4$bg, type='l')
		lines(calcs()$z5$x, calcs()$z5$bg, type='l')

		abline(v=c(calcs()$x0, calcs()$x0+calcs()$scaled.stripeSep))
		# calculate.peak.AUCs(calcs()$x, calcs()$z2$sig.rel, nearestTo = c(calcs()$x0), peak.neighlim = 10*scale$scale, valley.neighlim = 10*scale$scale, plot.polygons = T, min.h=15, min.h.rel=F)
		# calculate.peak.AUCs(calcs()$x, calcs()$z2$sig.rel, nearestTo = c(calcs()$x0+as.numeric(input$stripeSep)*scale$scale), peak.neighlim = 10*scale$scale, valley.neighlim = 10*scale$scale, plot.polygons = T, min.h=1.5, min.h.rel=F)
		lines(x=c(calcs()$ctrl.2.x-calcs()$scaled.stripeWidth/2, calcs()$ctrl.2.x+calcs()$scaled.stripeWidth/2), y=rep(calcs()$ctrl.2.hi,2))
		lines(x=c(calcs()$ctrl.2.x-calcs()$scaled.stripeWidth/2, calcs()$ctrl.2.x+calcs()$scaled.stripeWidth/2), y=rep(calcs()$ctrl.2.lo,2))
		lines(x=c(calcs()$test.2.x-calcs()$scaled.stripeWidth/2, calcs()$test.2.x+calcs()$scaled.stripeWidth/2), y=rep(calcs()$test.2.hi,2))
		lines(x=c(calcs()$test.2.x-calcs()$scaled.stripeWidth/2, calcs()$test.2.x+calcs()$scaled.stripeWidth/2), y=rep(calcs()$test.2.lo,2))
		# lines(x=c(calcs()$ctrl.2.x-as.numeric(input$stripeWidth)*isolate(scale$scale), calcs()$x0+as.numeric(input$stripeWidth)*isolate(scale$scale)), y=rep(calcs()$ctrl.2,2))
		# lines(x=c(calcs()$ctrl.2.x-as.numeric(input$stripeWidth)*isolate(scale$scale), calcs()$x0+as.numeric(input$stripeWidth)*isolate(scale$scale)), y=rep(0,2))
		# lines(x=c(calcs()$x0+as.numeric(input$stripeSep)*isolate(scale$scale)-as.numeric(input$stripeWidth)*isolate(scale$scale), calcs()$x0+as.numeric(input$stripeSep)*isolate(scale$scale)+as.numeric(input$stripeWidth)*isolate(scale$scale)), y=rep(calcs()$test.2,2))
		# lines(x=c(calcs()$x0+as.numeric(input$stripeSep)*isolate(scale$scale)-as.numeric(input$stripeWidth)*isolate(scale$scale), calcs()$x0+as.numeric(input$stripeSep)*isolate(scale$scale)+as.numeric(input$stripeWidth)*isolate(scale$scale)), y=rep(0,2))
		# if(is.na(calcs()$test.1$auc))
		# {
		# 	text(x=calcs()$test.1$peak.x, y=calcs()$test.1$peak.y, 'X', cex=1.5)
		# }
	})
	output$myTable <- renderTable({
		req(rv$results)
		temp <- copy(rv$results)
		lapply.data.table(temp, sig.digits, in.place=T, nSig=3)
		temp
	})

	output$downloadData <- downloadHandler(
		filename = function() {
			# paste("data-", Sys.Date(), ".csv", sep="")
			paste("data_", Sys.Date(), ".zip", sep = "")
		},
		content = function(file) {
			req(rv$results)

			temp_directory <- file.path(tempdir(), as.integer(Sys.time()))
			dir.create(temp_directory)

			temp <- copy(rv$results)
			lapply.data.table(temp, sig.digits, in.place=T, nSig=3)
			write.csv(temp, file.path(temp_directory, 'Values.csv'))

			for(fname in names(rv$photos))
			{
				png::writePNG(rv$photos[[fname]]/255, file.path(temp_directory, paste0(fname, '.png')))
			}

			# reactiveValuesToList(to_download) %>%
			# 	imap(function(x,y){
			# 		if(!is.null(x)){
			# 			file_name <- glue("{y}_data.csv")
			# 			readr::write_csv(x, file.path(temp_directory, file_name))
			# 		}
			# 	})


			zip::zip(
				zipfile = file,
				files = dir(temp_directory),
				root = temp_directory
			)
		}
	)
}

# Run the application
shinyApp(ui = ui, server = server)
