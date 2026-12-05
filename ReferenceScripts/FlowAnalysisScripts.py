# import sys
import math
import numpy as np
import cv2 as cv
# from matplotlib import pyplot as plt
from datatable import dt, f, update, by
import jbase as j
import ROIs
import skimage.io
import skimage.color
import skimage.filters
import skimage.measure
from skimage.transform import rescale
import copy
#from matplotlib import rcParams
#rcParams['font.family'] = 'sans-serif'
#rcParams['font.sans-serif'] = ['Open Sans']
#rcParams["axes.labelweight"] = "light"
#rcParams["font.weight"] = "light"
import matplotlib.pyplot as m # https://matplotlib.org/stable/tutorials/introductory/quick_start.html#sphx-glr-tutorials-introductory-quick-start-py
import pandas as pd
from zipfile import ZipFile
import datetime
import tempfile
from skimage.draw import line
import time
from pathlib import Path
import natsort
import xlsxwriter

def setParam(name, value):
	global params
	params[name] = value

def getParam(name, default=None):
	global params
	if name not in params.keys():
		setParam(name=name, value=default)
	return(params[name])

def getStripeKernel(stripeWidth=125, ny=5):
	stripeWidth = int(stripeWidth)
	stripeHeight = int(stripeWidth*ny)
	if(stripeWidth % 2 == 0):
		stripeWidth = stripeWidth + 1
	if(stripeHeight % 2 == 0):
		stripeHeight = stripeHeight + 1
	k = np.ones((stripeHeight, stripeWidth*3), dtype=np.float64)
	k[:,j.seq(stripeWidth,stripeWidth*2-1)] = 0
	k = k/(np.sum(k))
	k[:,j.seq(stripeWidth,stripeWidth*2-1)] = -1/((stripeWidth)*(stripeHeight))
	return k,stripeWidth,stripeHeight

def blurStripe(gray, stripeWidth=125, scale=1.0, ny=5, invert=False):
	
	k,tempWidth,tempHeight = getStripeKernel(stripeWidth=stripeWidth*scale, ny=ny)
	if(invert==True):
		ret = cv.filter2D(src=j.invertIm(gray), ddepth=-1, kernel=k)
	else:
		ret = cv.filter2D(src=gray, ddepth=-1, kernel=k)
	
	# set the top and bottom border to 0 to ensure the peaks are not on the edge
	# of the image
	blackWidth = int(0.2*stripeWidth)
	ret[0:blackWidth,:] = 0
	ret[(ret.shape[0]-blackWidth-1):(ret.shape[0]-1),:] = 0
	ret = cv.GaussianBlur(ret,(tempWidth,tempHeight*2+1),0)
	return ret

def getMaxNearXY(gray, guessX, guessY, minSpacing, invert=False):
	# Get local maxima nearest the guess location
	maxima = j.getMaxima(gray, minSpacing=int(minSpacing), invert=invert, closestToRC=(gray.shape[0]*guessY, gray.shape[1]*guessX))
	
	#print(guessX*gray.shape[1])
	#print(maxima)
	#print(gray.shape)
	if maxima.shape[0]==0:
		return -1, -1, maxima
	
	# sort "cleverly" to get the peack we want.
	maxima.cbind(dt.Frame({'DistRank':j.getRanks(maxima['dist'].to_numpy())}))
	maxima['newDist'] = maxima[:, f.value / f.DistRank]
	maxima = maxima[:, :, dt.sort('newDist', reverse=True)]
	print(maxima)
	
	# grab the highest ranking peak
	x = maxima[0,'c']
	y = maxima[0,'r']
	
	
	# Threshold the image to half the max of the closes maxima
	th3,ret3 = cv.threshold(gray,maxima[0,'value']/2,255,cv.THRESH_BINARY)
	
	# Label the thresholded regions
	labeled_image, count = skimage.measure.label(ret3.astype(bool), connectivity=2, return_num=True)
	props = dt.Frame(skimage.measure.regionprops_table(labeled_image, properties=('label','area','centroid')))
	
	# Find the label corresponding to the closest maxima
	labelToGet = labeled_image[y,x]
	
	# Return the centroid of that thresholded region
	y = np.array(props[f.label==labelToGet,:]['centroid-0'])[0,0]
	x = np.array(props[f.label==labelToGet,:]['centroid-1'])[0,0]
	return x, y, maxima

def getLineProfile(gray, guessX=0.333, guessY=0.5, minSpacing=0.1, stripeWidth=125, ny=1, profile_width=125, method='mean', q=0.5, save_path=None):
	"""Return a tuple that is 1) the thresholded and labeled image as numpy array, 2) a line profile measurement as a numpy vector, and 3) the dictionary of line profile parameters (x1, y1, x2, y2, width)"""

	# img = cv.imread(img_path)
	if np.max(gray) <= 1:
		gray = (gray*255).astype('uint8')
	else:
		gray = gray.astype('uint8') #cv.cvtColor(np.asarray(img), cv.COLOR_BGR2GRAY)
	
	# blur = cv.GaussianBlur(gray,(25,25),0)
	# th3,ret3 = cv.threshold(blur,0,255,cv.THRESH_BINARY_INV+cv.THRESH_OTSU)
	# th3 = th3*thresh_mult
	# th3,ret3 = cv.threshold(blur,th3,255,cv.THRESH_BINARY_INV)
	# # perform connected component analysis
	# labeled_image, count = skimage.measure.label(ret3.astype(bool), connectivity=2, return_num=True)
	# # plt.imshow(gray)
	# # plt.title('gray')
	# 
	# props = dt.Frame(skimage.measure.regionprops_table(labeled_image, properties=('label','area','centroid')))
	# props.names = {'centroid-0':'row', 'centroid-1':'col'}
	# props[:, update(dist=dt.math.sqrt(dt.math.pow(f.row-gray.shape[0]*guessY, 2) + dt.math.pow(f.col-gray.shape[1]*guessX, 2))), by('label')]
	# props[:, update(score=f.area/(f.dist**loc_weight))]
	# x = props[f.score==dt.max(f.score),'col'].to_list()[0][0]
	# y = props[f.score==dt.max(f.score),'row'].to_list()[0][0]
	# print('here')
	# print(gray)
	blur = blurStripe(gray=gray, stripeWidth=stripeWidth, scale=1, ny=ny, invert=getParam('channel','G')=='R/G')
	if save_path is not None:
		cv.imwrite(save_path, j.adjustIntensity(blur, 0, np.max(blur), 0, 255))
	
	# print(blur)
	# print('now here')
	x,y,maxima = getMaxNearXY(blur, guessX=guessX, guessY=guessY, minSpacing=stripeWidth*minSpacing, invert=False)
	# x,y,maxima = getControlXY(gray=gray, guessX=guessX, guessY=guessY, stripeWidth=stripeWidth, invert=True)
	
	if maxima.shape[0]==0:
		return {'maxima':maxima, 'blur':blur, 'signal':None, 'x1':x, 'y1':y, 'x2':gray.shape[1]-1, 'y2':y, 'width':profile_width}
	
	# profileY = int(guessY*gray.shape[0])
	prof = ROIs.LineProfile(0, y, gray.shape[1]-1, y, width=profile_width)
	prof_int = prof.getProfile(gray=gray, method=method, q=q)
	
	return {'maxima':maxima, 'blur':blur, 'signal':prof_int, 'x1':x, 'y1':y, 'x2':gray.shape[1]-1, 'y2':y, 'width':profile_width}
	# plt.imshow(gray)
	# plt.axhline(y=y-width/2,color='red', lw=1, linestyle='--')
	# plt.axhline(y=y,color='red', lw=2)
	# plt.axhline(y=y+width/2,color='red', lw=1, linestyle='--')
	# plt.axvline(x=x,color='red', lw=1, linestyle='--')
	# plt.axvline(x=x+r.stripeSep,color='red', lw=1, linestyle='--')
	# plt.title('gray')


def getNextImage():
	global imIndex
	# Do some error checking
	if(getParam('rotate',0)%90 != 0 or getParam('rotate',0) > 360 or getParam('rotate',0) < -360):
		raise NameError('Rotation angle must be a multiple of 90 and in the range of -360 to 360')
	
	
	if getParam('channel','G') in ['R','G','B']:
		im = cv.imread(str(getParam('files')[imIndex]))[:,:,channelIndex(getParam('channel','G'))]
	else:
		im_R = np.float32(cv.imread(str(getParam('files')[imIndex]))[:,:,channelIndex('R')])
		im_G = np.float32(cv.imread(str(getParam('files')[imIndex]))[:,:,channelIndex('G')])
		if getParam('channel','G') == 'R/G':
			im_G[im_G==0] = 1.0
			im = (im_R)/(im_G)
			im = j.adjustIntensity(im, np.median(im), 10, 0, 255, clip=True)
		else:
			im_R[im_r==0] = 1
			im = (im_G)/(im_R)
	# Crop the image
	y = getParam('cropTop',0)
	h = getParam('cropHeight', im.shape[0]-y-1)
	x = getParam('cropLeft',0)
	w = getParam('cropWidth', im.shape[1]-x-1)
	im = im[y:(y+h), x:(x+w)]
	
	# Rotate the image
	if(getParam('rotate',0) == 90 or getParam('rotate',0) == -270):
		im = cv.rotate(im, cv.ROTATE_90_CLOCKWISE)
	if(getParam('rotate',0) == -90 or getParam('rotate',0) == 270):
		im = cv.rotate(im, cv.ROTATE_90_COUNTERCLOCKWISE)
	if(getParam('rotate',0) == 180 or getParam('rotate',0) == -180):
		im = cv.rotate(im, cv.ROTATE_180)
	
	# Save the cropped image
	if getParam('channel', 'G') in ['R','G','B']:
		cv.imwrite(str(Path(getParam('folder')) / (getParam('resultsSubFolder') + '/Crop_' + getParam('files')[imIndex].name)), im)
	else:
		cv.imwrite(str(Path(getParam('folder')) / (getParam('resultsSubFolder') + '/Crop_' + getParam('files')[imIndex].name)), im)

	# Convert to floating point for next operations
	if getParam('channel','G') in ['R','G','B']:
		im = im.astype(np.float16)/255.0	
	setParam('capture', im)
	updatePlots()
	
	# Aggregate results
	setParam('data', pd.concat([getParam('data'), pd.DataFrame({'Folder':[getParam('folder')], 'File':[getParam('files')[imIndex].stem], 'Label':[getParam('Label')], 'Channel':[getParam('channel')], 'TA':["{:.3f}".format(getParam('test2A'))], 'TB':["{:.3f}".format(getParam('test2B'))], 'C':["{:.3f}".format(getParam('ctrl2'))], 'TACRatio':["{:.3f}".format(getParam('test2A')/getParam('ctrl2'))], 'TBCRatio':["{:.4f}".format(getParam('test2B')/getParam('ctrl2'))], })]))
	# makeZip()

def channelIndex(channel):
	if channel not in ['R','G','B']:
		raise Exception('Requested channel must be R, G, or B.')
	return ['B','G','R'].index(channel)

def drawLine(im, x1, y1, x2, y2, value=0):
	rr, cc = line(round((im.shape[0]-1)-y1), round(x1), round((im.shape[0]-1)-y2), round(x2))
	im[rr, cc] = value
	return

def updatePlots():
	global imIndex
	dims = getParam('capture').shape
	
	#ProfileContent{'maxima':maxima, 'blur':blur, 'signal':prof_int, 'x1':x, 'y1':y, 'x2':gray.shape[1]-1, 'y2':y, 'width':profile_width}
	profile = getLineProfile(gray=getParam('capture'), guessX=float(getParam('guessX')), guessY=float(getParam('guessY')), minSpacing=float(getParam('minSpacing')), stripeWidth=float(getParam('stripeWidth')), ny=float(getParam('ny')), profile_width=float(getParam('profileWidth')), method=getParam('method'), q=float(getParam('quantile')), save_path=str(Path(getParam('folder')) / (getParam('resultsSubFolder') + '/StripeDetectionBlur_' + getParam('files')[imIndex].name)))
	x0 = profile['x1']
	y0 = profile['y1']
	x = np.array(profile['signal'][0])
	z = np.array(profile['signal'][2])
	daMethod = profile['signal'][4]
	
	#### FLIP THE DATA SO THE BLACK LINES BECOME WHITE LINES
	if getParam('channel','G') != 'R/G': # Then don't invert the line profile
	# 	z = j.adjustIntensity(z, 0, 255, 0, 255) 
	# else:
		if getParam('channel','G') == 'G/R':
			z = j.adjustIntensity(z, 0, 1, 255, 0)
		else:
			z = j.adjustIntensity(z, 0, 255, 255, 0)

	#### FIND THE "BACKGROUND" IN THE INVERTED SPACE
	# baseline params
	LAMBDA = float(getParam('stripeWidth'))*float(getParam('bg_LAMBDA'))
	p = 10.**(-1.*float(getParam('bg_p')))
	p2 = 10.**(-1.*(float(getParam('bg_p'))+1))
	presmoothSD = None if float(getParam('presmoothFactor')) < 0 else 10**float(getParam('presmoothFactor')) #float(getParam('stripeWidth'))*(10**(-1*float(getParam('presmoothFactor')))

	# quantification smooth params
	w = float(getParam('stripeWidth'))/4

	# # offsets
	# float(getParam('stripeSep')) = as.numeric(input$stripeSep)*isolate(scale$scale)
	# float(getParam('stripeWidth')) = as.numeric(input$stripeWidth)*isolate(scale$scale)

	### Calculate the baseline of the raw data ###
	z2 = j.calculateBaseline(x=z, LAMBDA=LAMBDA, p=p, niter=30, presmoothSD=presmoothSD, postsmoothSD=None)
	# st.text(str(j.adjustIntensity(z2['smooth'], oldMin=z2['bg'], oldMax=255, newMin=0, newMax=255).size))
	# st.text(str(w))
	
	### STRETCH THE DATA TO EXTEND THE BASLINE DOWN TO ZERO ###
	z2['sig_rel'] = j.adjustIntensity(z, oldMin=z2['bg'], oldMax=255, newMin=0, newMax=255)

	# Apply noise suppression
	z2['sig_rel'] = j.suppressNoise(z2['sig_rel'], noiseLevel=getParam('noiseLevel', 1), suppressionFactor=getParam('suppressionFactor',1), medianWindowWidth=getParam('medianWindowWidth',1))
	
	# ### Store a version of the data smoothed by a Gaussian for finding "peaks" of the T and C lines
	z3 = j.rollGaussian(z2['sig_rel'], w=w)

	# test.2 = max(z3[np.abs(x-(x0+float(getParam('stripeSep')))) < float(getParam('stripeWidth'))])
	# ctrl.2 = max(z3[np.abs(x-x0) < float(getParam('stripeWidth'))])
	
	ssA = float(getParam('stripeSepA'))
	ssB = float(getParam('stripeSepB'))
	win = float(getParam('bg_win'))
	width = float(getParam('stripeWidth'))
	
	### Do a localized background measurement that largely relies on the "shoulders" of the CONTROL line ###
	z4 = j.calculateBaseline(x=z2['sig_rel'][np.abs(x-x0) < float(getParam('bg_win'))*float(getParam('stripeWidth'))], LAMBDA = LAMBDA*2, p=p, niter=30, presmoothSD=presmoothSD, postsmoothSD=None)
	# st.text(str(float(getParam('bg_win'))*float(getParam('stripeWidth'))))
	# st.text(str(np.where(np.abs(x-x0) < float(getParam('bg_win'))*float(getParam('stripeWidth')))[0]))
	# st.text(str(x.size))
	z4['x'] = np.int64(x[np.where(np.abs(x-x0) < float(getParam('bg_win'))*float(getParam('stripeWidth')))[0]])
	z4_peakSearch = np.int64(x[np.where(np.abs(x-x0) < (width/2.0))[0]])
	# print(z4_peakSearch)
	
	### Do a localized background measurement that largely relies on the "shoulders" of the B TEST Line (closest to the control line) ###
	z5 = j.calculateBaseline(z2['sig_rel'][np.where(np.abs(x-(x0+ssB)) < win*width)[0]], LAMBDA = LAMBDA*2, p=p, niter=30, presmoothSD = presmoothSD, postsmoothSD=None)
	z5['x'] = np.int64(x[np.where(np.abs(x-(x0+ssB)) < win*width)[0]])
	z5_peakSearch = np.int64(x[np.where(((x-x0) < 0.5*ssB) & ((x-x0) > (0.5*(ssA-ssB)+ssB)) & (np.abs(x-(x0+ssB)) < win*width/2.0))[0]])
	
	### Do a localized background measurement that largely relies on the "shoulders" of the A TEST Line (farthest to the control line) ###
	z6 = j.calculateBaseline(z2['sig_rel'][np.where(np.abs(x-(x0+ssA)) < win*width)[0]], LAMBDA = LAMBDA*2, p=p, niter=30, presmoothSD = presmoothSD, postsmoothSD=None)
	z6['x'] = np.int64(x[np.where(np.abs(x-(x0+ssA)) < win*width)[0]])
	z6_peakSearch = np.int64(x[np.where(((x-x0) < (0.5*(ssA-ssB)+ssB)) & (np.abs(x-(x0+ssA)) < win*width/2.0))[0]])
	# print(z6_peakSearch)
	
	# st.text(str(x))
	# st.text(str(z4['x']))
	# st.text(str(np.argmax(j.zWhereXinY(z3, x, z4['x']))))
	# st.text(str(np.argmax(j.zWhereXinY(z3, x, z4['x']))))
	# breakpoint()
	ctrl2i = int(np.argmax(j.zWhereXinY(z3[z4['x']]-z4['bg'], z4['x'], z4_peakSearch)))
	test2iB = int(np.argmax(j.zWhereXinY(z3[z5['x']]-z5['bg'], z5['x'], z5_peakSearch)))
	test2iA = int(np.argmax(j.zWhereXinY(z3[z6['x']]-z6['bg'], z6['x'], z6_peakSearch)))
	# ctrl2i = np.argmax((z3[z4_peakSearch])
	# test2iB = np.argmax(z3[z5_peakSearch])
	# test2iA = np.argmax(z3[z6_peakSearch])
	ctrl2x = int(z4_peakSearch[ctrl2i])
	test2xB = int(z5_peakSearch[test2iB])
	test2xA = int(z6_peakSearch[test2iA])
	# ctrl2x = int(z4_peakSearch[ctrl2i])
	# test2xB = int(z5_peakSearch[test2iB])
	# test2xA = int(z6_peakSearch[test2iA])
	# st.text(f'{ctrl2i} {test2i} {ctrl2x} {test2x}')
	ctrl2hi = z3[ctrl2x]
	ctrl2lo = j.zWhereXinY(z4['bg'], z4['x'], ctrl2x)
	test2hiB = z3[test2xB]
	test2loB = j.zWhereXinY(z5['bg'], z5['x'], test2xB)
	test2hiA = z3[test2xA]
	test2loA = j.zWhereXinY(z6['bg'], z6['x'], test2xA)
	ctrl2 = ctrl2hi-ctrl2lo
	test2B = test2hiB-test2loB
	test2A = test2hiA-test2loA
	
	# par(mar=c(6,6,1,1), mgp=c(4,1,0))
	# plot(calcs()$x, calcs()$z2$sig.rel, type='l', cex.lab=1.8, cex.axis=1.8, las=1, ylab='Signal [au]', xlab='x Location [pixels]')

	fig, ax = m.subplots()
	fig.set_figheight(4)
	fig.set_figwidth(5)
	ax.plot(x,z)
	ax.set_xlabel('Position [px]')
	ax.set_ylabel('Signal [au]')
	ax.plot(x, z2['bg'])
	m.savefig(Path(getParam('folder')) / (getParam('resultsSubFolder') + '/fig_' + getParam('files')[imIndex].stem + '.png'), dpi=300, bbox_inches='tight')
	m.close()
	setParam('fig',fig)
	
	plot, ax = m.subplots()
	plot.set_figheight(2.5)
	plot.set_figwidth(7.5)
	ax.plot(x,z2['sig_rel'])
	ax.set_xlabel('Position [px]')
	ax.set_ylabel('Signal [au]')
	ax.plot(z4['x'], z4['bg'], '-', color='orange')
	ax.plot(z5['x'], z5['bg'], '-', color='orange')
	ax.plot(z6['x'], z6['bg'], '-', color='orange')
	ax.axvline(x0)
	ax.plot([ctrl2x-float(getParam('stripeWidth'))/2, ctrl2x+float(getParam('stripeWidth'))/2], [ctrl2hi,ctrl2hi], 'bo', ms=3)
	ax.plot([ctrl2x-float(getParam('stripeWidth'))/2, ctrl2x+float(getParam('stripeWidth'))/2], [ctrl2lo,ctrl2lo], 'ro', ms=3)
	ax.plot([test2xB-float(getParam('stripeWidth'))/2, test2xB+float(getParam('stripeWidth'))/2], [test2hiB,test2hiB], 'bo', ms=3)
	ax.plot([test2xB-float(getParam('stripeWidth'))/2, test2xB+float(getParam('stripeWidth'))/2], [test2loB,test2loB], 'ro', ms=3)
	ax.plot([test2xA-float(getParam('stripeWidth'))/2, test2xA+float(getParam('stripeWidth'))/2], [test2hiA,test2hiA], 'bo', ms=3)
	ax.plot([test2xA-float(getParam('stripeWidth'))/2, test2xA+float(getParam('stripeWidth'))/2], [test2loA,test2loA], 'ro', ms=3)
	m.ylim([0,getParam('xlim',150)])
	m.savefig(Path(getParam('folder')) / (getParam('resultsSubFolder') + '/plot_' + getParam('files')[imIndex].stem + '.png'), dpi=300, bbox_inches='tight')
	setParam('plot', plot)
	m.close()
	
	setParam('captureDraw', copy.copy(getParam('capture')))
	# Horizontal Lines
	drawLine(getParam('captureDraw'), 0, getParam('captureDraw').shape[0]-profile['y1']+profile['width']/2, profile['x2']-1, getParam('captureDraw').shape[0]-profile['y2']+profile['width']/2)
	drawLine(getParam('captureDraw'), 0, getParam('captureDraw').shape[0]-profile['y1'], profile['x2']-1, getParam('captureDraw').shape[0]-profile['y2'])
	drawLine(getParam('captureDraw'), 0, getParam('captureDraw').shape[0]-profile['y1']-profile['width']/2, profile['x2']-1, getParam('captureDraw').shape[0]-profile['y2']-profile['width']/2)
	# Vertical Lines
	drawLine(getParam('captureDraw'), profile['x1'], 0, profile['x1'], getParam('captureDraw').shape[0]-1)
	drawLine(getParam('captureDraw'), profile['x1']+float(getParam('stripeSepB')), 0, profile['x1']+float(getParam('stripeSepB')), getParam('captureDraw').shape[0]-1)
	drawLine(getParam('captureDraw'), profile['x1']+float(getParam('stripeSepA')), 0, profile['x1']+float(getParam('stripeSepA')), getParam('captureDraw').shape[0]-1)
	drawLine(getParam('captureDraw'), test2xB, 0, test2xB, getParam('captureDraw').shape[0]-1, value=0.5)
	drawLine(getParam('captureDraw'), test2xA, 0, test2xA, getParam('captureDraw').shape[0]-1, value=0.5)
	setParam('captureDraw', j.adjustIntensity(getParam('captureDraw'), np.min(getParam('captureDraw')), np.max(getParam('captureDraw')), 0, 255).astype(np.uint8))
	cv.imwrite(str(Path(getParam('folder')) / (getParam('resultsSubFolder') + '/ImDraw_' + getParam('files')[imIndex].name)), getParam('captureDraw'))

	# # rv['results'] = rbindlist(list(isolate(rv$results), data.table(Note=isolate(as.character(input$note)), Channel=as.character(input$channel), T.peak=test.2, C.peak=ctrl.2, Ratio.peak=test.2/ctrl.2, x=x0, y=y0)))
	setParam('x0', x0)
	setParam('y0', y0)
	setParam('x', x)
	setParam('z', z)
	setParam('z2', z2)
	setParam('z3', z3)
	setParam('z4', z4)
	setParam('z5', z5)
	setParam('z6', z6)
	setParam('dims', dims)
	setParam('profile', profile)
	setParam('ctrl2x', ctrl2x)
	setParam('ctrl2hi', float(ctrl2hi))
	setParam('ctrl2lo', float(ctrl2lo))
	setParam('ctrl2', float(ctrl2))
	setParam('test2xB', test2xB)
	setParam('test2hiB', float(test2hiB))
	setParam('test2loB', float(test2loB))
	setParam('test2B', float(test2B))
	setParam('test2xA', test2xA)
	setParam('test2hiA', float(test2hiA))
	setParam('test2loA', float(test2loA))
	setParam('test2A', float(test2A))
	# return {'x0'=x0, 'y0'=y0, 'x'=x, 'z'=z, 'z2'=z2, 'z3'=z3, 'z4'=z4, 'z5'=z5, 
	#'dims'=dims, 'profile'=profile, 'ctrl2x'=ctrl2x, 'ctrl2hi'=ctrl2hi, 'ctrl2lo'=ctrl2lo, 
	#''ctrl2'=ctrl2, 'test2x'=test2x, 'test2hi'=test2hi, 'test2lo'=test2lo, 'test2'=test2,
	#''temp2'=temp2, 'stripeSep'=float(getParam('stripeSep')), 'stripeWidth'=float(getParam('stripeWidth')), 'daMethod'=daMetho}

def writeXlsx(df, sheet_name='Sheet 1'):
	path = Path(getParam('folder')) / (getParam('resultsSubFolder') + '/results.xlsx')
	writer = pd.ExcelWriter(path, engine='xlsxwriter')
	df.to_excel(writer, sheet_name=sheet_name, index=False)
	wb = writer.book
	ws = wb.get_worksheet_by_name(sheet_name)
	
	col = len(df.columns)
	ws.set_column(xlsxwriter.worksheet.xl_col_to_name(col) + ':' + xlsxwriter.worksheet.xl_col_to_name(col+1), 30)
	rows = len(df.index)
	
	for i in j.seq(0,rows-1):
		fileToGet = Path(getParam('folder')) / (getParam('resultsSubFolder') + '/ImDraw_' + df['File'].iloc[i] + getParam('files')[0].suffix)
		plotToGet = Path(getParam('folder')) / (getParam('resultsSubFolder') + '/plot_' + df['File'].iloc[i] + '.png')
		ws.insert_image(xlsxwriter.worksheet.xl_rowcol_to_cell(i+1,col),fileToGet, {'x_scale': 0.11, 'y_scale': 0.11})
		ws.insert_image(xlsxwriter.worksheet.xl_rowcol_to_cell(i+1,col+1),plotToGet, {'x_scale': 0.25, 'y_scale': 0.25})
		# ws.insert_image('A1',"C:/Users/accou/Downloads/11.8.22 LOD and U-LAM-20221115T195914Z-001/11.8.22 LOD and U-LAM/Python Output/ImDraw_0_1 x.jpg", {'x_scale': 0.1, 'y_scale': 0.1})
		ws.set_row_pixels(i+1, 55)
	wb.close()

def initializeFilesAndFolders():
	# Get the files and initialize the results table
	p = Path(getParam('folder')).glob('*.' + getParam('imExtension','jpg'))
	setParam('files', [x for x in p if x.is_file()])
	setParam('files', [x for _, x in natsort.natsorted(zip([x.name for x in getParam('files')], getParam('files')))]) # Sort the files by filename
	setParam('data', pd.DataFrame({'Folder':[], 'File':[], 'Label':[], 'Channel':[], 'TA':[], 'TB':[], 'C':[], 'TACRatio':[], 'TBCRatio':[]}))

	print(getParam('files', 'No files found! Check path.'))
	# Create the output directory
	Path(getParam('folder') + '/' + getParam('resultsSubFolder')).mkdir(parents=True, exist_ok=True)