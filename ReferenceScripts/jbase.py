'''
Created on Mar 19, 2022

@author: jaywarrick
'''
import math
import numpy as np
import cv2 as cv
import skimage
from skimage.feature import peak_local_max
from scipy import sparse
from scipy.sparse.linalg import spsolve
import pandas as pd
import itertools # For expand_grid functions
import inspect
from datatable import dt, f, update, sort
import types
import dis # getBodyParams
from natsort import natsort_keygen
import warnings
import seaborn as sns
import matplotlib.pyplot as plt
# from streamlit.scriptrunner.script_run_context import add_script_run_ctx

left_weights = None
left_threshold = None
right_weights = None
right_threshold = None

j_params = {}

def setParam(name, value):
	j_params[name] = value

def getParam(name, default=None):
	if name not in j_params.keys():
		setParam(name=name, value=default)
	return(j_params[name])

def getDefault(value, default):
	if (value is None):
		return default
	else:
		return value

def resizeIm(x, scale, anti_aliasing=True, preserve_range=False):
	return skimage.transform.rescale(image=x, scale=scale, anti_aliasing=anti_aliasing, preserve_range=preserve_range)

def seq(start, stop, step=1, length=None, precision=10):
	"""Create a vector of numbers"""
	
	def isGood(item, start, stop, precision=10):
		return ((item-stop) <= 0 and (item-start) >= 0 ) or ((item-stop) >= 0 and (item-start) <= 0 ) or round(item-stop, precision) == 0
	
	if length!=None:
		ret = np.linspace(start, stop, length)
		return ret.tolist()
	else:
		length = round(1+abs((stop-start)/step))
		if stop < start and step > 0:
			step = -1*step
		return list(filter(lambda item: isGood(item=item, start=start, stop=stop, precision=precision), np.arange(0,length)*step+start))

def div(a, b, precision=10):
		"""Safe division"""
		# import math
		if abs(b-0) < 1**-precision:
			return math.inf
		else:
			return a/b

def getWeight(x, x50, p=2):
	return(1/(1+pow(x/(x50), p)))

def getControlXY(gray, radMax=350, p=2, delta=0.0000001):
	"""Find the XY location of the control stripe"""
	h = len(gray)
	w = len(gray[0])
	guessRows=h/2
	guessCols=w/3
	# leftBias = gray.astype(np.float32)/255.
	temp = gray.astype(np.float32)/255.
	daMax = np.max(gray)
	daMin = np.min(gray)
	for i in seq(0,len(gray)-1):
		for j in seq(0,len(gray[0])-1):
			if(gray[i][j]==0):
				temp[i][j]=delta
			else:
				blah1 = 1/(1+pow(1-(daMax-gray[i][j])/(daMax-daMin), p))
				r = math.sqrt((guessRows-i)*(guessRows-i)+(guessCols-j)*(guessCols-j))
				blah2 = 1/(1+pow((r)/(radMax), p))
				temp[i][j] = blah1*blah2
	#			 # print("[" + str(i) + "," + str(j) + "] = " + str(blah))
	mult = 1.2
	portion = temp[int(guessRows-mult*radMax):int(guessRows+mult*radMax),int(guessCols-mult*radMax):int(guessCols+mult*radMax)]
	th2 = cv.threshold((portion*255.).astype('uint8'),0,255,cv.THRESH_BINARY+cv.THRESH_OTSU)
	print(th2[0])
	
	# Get the position of the spot.
	x = range(0, th2[1].shape[0])
	y = range(0, th2[1].shape[1])
	(X,Y) = np.meshgrid(x,y)
	denom = th2[1].sum().astype("float")
	x_coord = (X*th2[1]).sum() / denom
	y_coord = (Y*th2[1]).sum() / denom
	th2,temp2 = cv.threshold((temp*255).astype('uint8'),int(th2[0]),255,cv.THRESH_BINARY)
	# print(str(temp))
	retRow = guessRows-mult*radMax+y_coord
	retCol = guessCols-mult*radMax+x_coord
	print(retRow)
	print(retCol)
	return (temp*255).astype('uint8'), temp2, th2, retRow, retCol

def getBestMaxNearest(maxima, NormX, NormY):
	return
	# maxima is a DataFrame returned from jbase.getMaxima
	
	# 	ret[:, update(dist=dt.math.sqrt(dt.math.pow(f.r-closestToRC[0],2)+dt.math.pow(f.c-closestToRC[1],2)))]
	# 	ret = ret[:,:,sort(f.dist)]
	# 	# sort "cleverly" to get the peack we want.
	# 	j.calc(maxima, merge=True, a=lambda dist: dt.Frame({'DistRank':j.getRanks(maxima['dist'].to_numpy())}))
	# 	maxima['newDist'] = maxima[:, f.value / f.DistRank**2]
	# 	maxima = maxima[:, :, dt.sort('newDist', reverse=True)]

def getMaxima(gray, minSpacing, invert=False, closestToRC=None):
	"""Get the maxima of an image and return a datatable of their locations and intensity in decreasing order of intensity"""
	daRows=[]
	daCols=[]
	value=[]
	if(invert==True):
		if(np.max(gray) <= 1):
			blah = peak_local_max(255-gray*255, minSpacing)
		else:
			blah = peak_local_max(255-gray, minSpacing)
	else:
		blah = peak_local_max(gray, minSpacing)
	if(blah.shape[0] == 0):
		return(dt.Frame(dict(r=[], c=[], value=[])))
	for i in seq(0,max(blah.shape[0]-1,0)):
		daRows.append(blah[i][0])
		daCols.append(blah[i][1])
		value.append(float(gray[daRows[-1],daCols[-1]]))
	ret = dt.Frame(dict(r=daRows, c=daCols, value=value))
	if(closestToRC is None):
		if(invert==True):
			ret = ret[:,:,sort(f.value)]
		else:
			ret = ret[:,:,sort(-f.value)]
	else:
		ret[:, update(dist=dt.math.sqrt(dt.math.pow(f.r-closestToRC[0],2)+dt.math.pow(f.c-closestToRC[1],2)))]
		ret = ret[:,:,sort(f.dist)]
	ret[:, 'id']=np.array(seq(1,ret.nrows))
	return ret

def getMaxima_pd(gray, minSpacing, invert=False, closestToRC=None):
	"""Get the maxima of an image and return a datatable of their locations and intensity in decreasing order of intensity"""
	daRows=[]
	daCols=[]
	value=[]
	if(invert==True):
		if(np.max(gray) <= 1):
			blah = peak_local_max(255-gray*255, minSpacing)
		else:
			blah = peak_local_max(255-gray, minSpacing)
	else:
		blah = peak_local_max(gray, minSpacing)
	if(blah.shape[0] == 0):
		return(pd.DataFrame(dict(r=[], c=[], value=[])))
	for i in seq(0,max(blah.shape[0]-1,0)):
		daRows.append(blah[i][0])
		daCols.append(blah[i][1])
		value.append(float(gray[daRows[-1],daCols[-1]]))
	ret = pd.DataFrame(dict(r=daRows, c=daCols, value=value))
	if(closestToRC is None):
		if(invert==True):
			ret = ret.sort_values(by='value', ascending=True) #ret[:,:,sort(f.value)]
		else:
			ret = ret.sort_values(by='value', ascending=False) #ret[:,:,sort(-f.value)]
	else:
		#ret[:, update(dist=dt.math.sqrt(dt.math.pow(f.r-closestToRC[0],2)+dt.math.pow(f.c-closestToRC[1],2)))]
		calc(ret, dist=lambda r, c: dt.math.sqrt(dt.math.pow(r-closestToRC[0],2)+dt.math.pow(c-closestToRC[1],2)))
		#ret = ret[:,:,sort(f.dist)]
		ret = ret.sort_values(by='dist', ascending=True)
	#ret[:, 'id']=np.array(seq(1,ret.nrows))
	ret['id'] = np.array(seq(1, len(ret)))
	
	return ret


def rank_simple(vector):
	return sorted(range(len(vector)), key=vector.__getitem__)

def sort_values(df, by):
	# Create a natsort key generator
	natsort_key = natsort_keygen()
	# Sort the DataFrame based on multiple columns using the natsort key
	df_sorted = df.sort_values(
	    by=by,  # Columns to sort by
	    key=natsort_key)                   # Apply natural sorting
	return df_sorted

def getIndices(values, indices):
	return [values[i] for i in indices]

def getRanks(a):
	n = len(a)
	ivec=rank_simple(a)
	svec=[a[rank] for rank in ivec]
	sumranks = 0
	dupcount = 0
	newarray = [0]*n
	for i in range(n):
		sumranks += i
		dupcount += 1
		if i==n-1 or svec[i] != svec[i+1]:
			averank = sumranks / float(dupcount) + 1
			for j in range(i-dupcount+1,i+1):
				newarray[ivec[j]] = averank
			sumranks = 0
			dupcount = 0
	return newarray

def rep(x, times=None, each=None):
	
	ret = None
	if(each is not None):
		ret = np.repeat(x, each)
	else: #if(times is not None):
		ret = [element for nestedlist in itertools.repeat(x,times) for element in nestedlist]
		
	if(isinstance(x, list) and isinstance(ret, list)):
		return ret
	if(isinstance(x, np.ndarray) and isinstance(ret, np.ndarray)):
		return ret
	elif(isinstance(x, np.ndarray) and isinstance(ret, list)):
		return np.array(ret)
	else: #if(isinstance(x, list) and isinstance(ret, np.array)):
		return list(ret)

def AUCdiff(y):
	n = len(y)
	A1 = np.trapz(y)  # Trapezoidal integration
	A2 = ((y[0] + y[-1]) / 2.0) * (n - 1)  # Area under the straight line
	# A2 = ((min(y)+y[n])/2.)*(n-1)
	# A2 = ((min(y[1], y[n])+y[n])/2.)*(n-1)
	return A2 - A1

def rollAUCdiff(y, window=8):
	if not isinstance(y, pd.Series):
		y = pd.Series(y)
	# Right aligned window (return value placed at right edge of window)
	return y.rolling(window=window, min_periods=window).apply(AUCdiff, raw=True).tolist()

def med_mad(data):
	med = np.median(data)
	return med, 1.4826*np.median(np.abs(data - med))

def odd(value):
	return ((value//2)*2 + 1)

def quantile_mean(s, q_lo=0.5, q_hi=1, *args, **kwargs):
	qv_lo = np.quantile(s, q_lo, *args, **kwargs)
	qv_hi = np.quantile(s, q_hi, *args, **kwargs)
	if(sum((s>=qv_lo) & (s<=qv_hi)) == 0):
		return float('nan')
	else:
		return np.mean(s[(s>=qv_lo) & (s<=qv_hi)])

def quantile_median(s, q_lo=0.5, q_hi=1, *args, **kwargs):
	qv_lo = np.quantile(s, q_lo, *args, **kwargs)
	qv_hi = np.quantile(s, q_hi, *args, **kwargs)
	if(sum((s>=qv_lo) & (s<=qv_hi)) == 0):
		return float('nan')
	else:
		return np.median(s[(s>=qv_lo) & (s<=qv_hi)])

def getBGMad(x, nMad=5, nRange=7):
	# Convert input to a pandas Series
	if isinstance(x, pd.Series):
		x_series = x
	else:
		x_series = pd.Series(x)

	# Compute rolling MAD with center alignment
	
	mads = x_series.rolling(window=nMad, center=True).apply(lambda x: med_mad(x)[1])
	mads = mads.dropna().sort_values().reset_index(drop=True)  # Remove NaNs and sort
	
	if len(mads) < nRange:
		raise Exception(f"After the mad rolling operation, there aren't enough non-NA values left (only {len(mads)} vs {nRange}) to perform the rolling range opertion. Reduce window sizes.")
	# Compute rolling range of MADs with center alignment
	ranges = mads.rolling(window=nRange, center=True).apply(lambda x: np.ptp(x))
	
	# Find the index of the minimum range and return the corresponding MAD
	min_range_idx = ranges.idxmin()
	return mads[min_range_idx]

def findFirstUpCrossing(x, y, thresh, undetected_value):
	"""
	Find the first upward crossing of a threshold in `y` and interpolate the crossing point.
	"""
	if not isinstance(y, np.ndarray):
		y = np.array(y)
	if not isinstance(x, np.ndarray):
		x = np.array(x)
	if hasattr(thresh, '__len__'):
		if len(thresh) == 1:
			thresh = thresh[0]
		else:
			raise Exception("thresh value has len > 1. Single value required")
	
	ret = undetected_value
	# Find the first index where y >= thresh
	indices = np.where(y >= thresh)[0]
	if len(indices) > 0 and indices[0] > 0:
		index = indices[0]
		# Linearly interpolate the crossing point
		crossing = ((thresh - y[index - 1]) / (y[index] - y[index - 1])) * (x[index] - x[index - 1]) + x[index - 1]
		ret = crossing
	return ret

def findFirstDownCrossing(x, y, thresh, undetected_value):
	"""
	Find the first downward crossing of a threshold in `y` and interpolate the crossing point.
	"""
	if not isinstance(y, np.ndarray):
		y = np.array(y)
	if not isinstance(x, np.ndarray):
		x = np.array(x)
	if hasattr(thresh, '__len__'):
		if len(thresh) == 1:
			thresh = thresh[0]
		else:
			raise Exception("thresh value has len > 1. Single value required")
	
	ret = undetected_value
	# Find the first index where y <= thresh
	indices = np.where(y <= thresh)[0]
	if len(indices) > 0 and indices[0] > 0:
		index = indices[0]
		# Linearly interpolate the crossing point
		crossing = ((thresh - y[index - 1]) / (y[index] - y[index - 1])) * (x[index] - x[index - 1]) + x[index - 1]
		ret = crossing
	return ret

# Convert to something like
def rollGaussian(x, w):
	if x is None:
		return None
	x = np.array(x)
	# Sigma is considered w/2
	x2 = np.insert(x, 0, np.repeat(x[0], 5*round(w)))
	x2 = np.append(x2, np.repeat(x[-1], 5*round(w)))
	gx = np.array(seq(-5*round(w), 5*round(w)))
	gaussian = np.exp(-(gx/(w/2))**2/2)
	gaussian = np.divide(gaussian, np.sum(gaussian))
	result = np.convolve(x2, gaussian, mode="same")
	return result[5*round(w):(5*round(w)+x.size)]

# import numpy as np
# from scipy import sparse
# from scipy.sparse.linalg import spsolve
def baselineALS(x, LAMBDA, p, niter=10):
	L = len(x)
	D = sparse.diags([1,-2,1],[0,-1,-2], shape=(L,L-2))
	D = LAMBDA * D.dot(D.transpose()) # Precompute this term since it does not depend on `w`
	w = np.ones(L)
	W = sparse.spdiags(w, 0, L, L)
	for i in range(niter):
		W.setdiag(w) # Do not create a new matrix, just update diagonal values
		Z = W + D
		z = spsolve(Z, w*x)
		w = p * (x > z) + (1-p) * (x < z)
	return {'baseline':z, 'corrected':np.subtract(x, z), 'w':w}



def calculateBaseline(x, LAMBDA=3, p=0.002, niter=30, presmoothSD=None, postsmoothSD=None):
	if presmoothSD is not None:
		x = rollGaussian(x=x, w=presmoothSD)
	
	ret = baselineALS(
		x=x,
		LAMBDA=LAMBDA,
		p=p,
		niter = niter
	)
	
	sig = ret['corrected']
	bg = ret['baseline']
	
	if postsmoothSD is not None:
		sig = rollGaussian(x=sig, w=postsmoothSD)
		bg = x-sig

	return pd.DataFrame({'sig':sig, 'bg':bg, 'wgts':ret['w'], 'smooth':x})

def rotateImage(im, degrees_ccw):
	(h, w) = im.shape[:2]
	center = (w // 2, h // 2)
	rotation_matrix = cv.getRotationMatrix2D(center=center, angle=degrees_ccw, scale=1.0)
	rotated_image = cv.warpAffine(im, rotation_matrix, (w, h))
	return rotated_image

def _min(x, Val):
	return min(x, Val)

def vMin(array, Val):
	temp = np.vectorize(_min)
	return temp(array, Val)

def _max(x, Val):
	return max(x, Val)

def vMax(array, Val):
	temp = np.vectorize(_max)
	return temp(array, Val)

def _adjustIntensity(x, oldMin, oldMax, newMin, newMax, trim=False):
	ratio = (newMax - newMin) / (oldMax - oldMin)
	offset = newMin - ratio*oldMin
	ret = x * ratio + offset
	if trim:
		if ret > newMax:
			ret = newMax
		if ret < newMin:
			ret = newMin
	return(ret)

def adjustIntensity(x, oldMin, oldMax, newMin, newMax, trim=False):
	temp = np.vectorize(_adjustIntensity)
	return temp(x, oldMin, oldMax, newMin, newMax, trim)

def whereXinY(x, y):
	if not isnp(x):
		x = np.array(x)
	if not isnp(y):
		y = np.array(y)
	return(np.where(np.isin(x, y))[0])

def xiny(x, y):
	if not isnp(x):
		x = np.array(x)
	if not isnp(y):
		y = np.array(y)
	return whereXinY(x,y)

def zWhereXinY(z, x, y):
	if not isnp(x):
		x = np.array(x)
	if not isnp(y):
		y = np.array(y)
	if not isnp(z):
		z = np.array(z)
	return z[whereXinY(x,y)]

def isnp(x):
	type(x).__module__ == np.__name__

def expand_grid_np(*itrs): # https://stackoverflow.com/a/12131385/1100107
	"""
	Cartesian product. Reversion is for compatibility with R.
	
	"""
	product = list(itertools.product(*reversed(itrs)))
	return np.array([[x[i] for x in product] for i in range(len(itrs))][::-1])

def expand_grid(*args, **kwargs):
	columns = []
	lst = []
	if args:
		columns += range(len(args))
		lst += args
	if kwargs:
		columns += kwargs.keys()
		lst += kwargs.values()
	return pd.DataFrame(list(itertools.product(*lst)), columns=columns)


def expand_grid_dict(dictionary):
   return pd.DataFrame([row for row in itertools.product(*dictionary.values())], 
					   columns=dictionary.keys())

def apply_pd(df, func, assignTo=None, by=None, axis=1, result_type='reduce', explode=True, chunk=False, debug=False):
	"""
	
	Parameters
	----------
	df : pandas DataFrame
		DataFrame on which to use 'apply'
	func : function (or lambda function)
		The function to apply to an axis of the dataframe
	axis : int
		Number of the axis on which to operate (axis=1 apply function to each row). The default is 1.
	result_type : None or string
		Parameter of pandas.DataFrame apply function (see help). The default is 'expand' 
		to expand a list of results with each result of the list placed into a new column
	explode : bool
		Whether to use of pd.DataFrame.explode to expand the lists of values within columns (if lists are present).
	debug : bool
		Flag that can be used within apply to enable use of 'breakpoint()'

	Returns
	-------
	pandas.DataFrame
		The resultant new columns of data
		
	Example
	-------
	data = pd.DataFrame({'R':[1,2,3], 'C':[4,5,6]})
	data[['R_C','RC']] = apply_pd(data, lambda R, C: [R-C, R+C], result_type='expand', axis=1)
	data

	"""
	if(by is None):
		return __apply_pd__(df=df, func=func, assignTo=assignTo, axis=axis, result_type=result_type, explode=explode, chunk=chunk)
	else:
		temp = df.groupby(by=by).agg(lambda x: list(x))
		return __apply_pd__(df=temp, func=func, assignTo=assignTo, axis=axis, result_type=result_type, explode=explode, chunk=chunk)

def getColNames(series_or_dataframe, to_omit=[]):
	if isinstance(series_or_dataframe, pd.DataFrame):
		return omit(series_or_dataframe.columns.to_list(), to_omit=to_omit)
	if isinstance(series_or_dataframe, pd.Series):
		if series_or_dataframe.name == None:
			return series_or_dataframe.index.to_list()
		else:
			return list(series_or_dataframe.name)

def omit(x:list, to_omit=[]):
	return [y for y in x if y not in to_omit]

def diff(x:list, y:list):
	return list(set(x) - set(y))

def runLambdaWithVars(myLambda, varDict, **kwargs):
	# breakpoint()
	bound_lambda = types.FunctionType(
		myLambda.__code__,  # Copy function bytecode
		varDict,
		myLambda.__name__,
		myLambda.__defaults__,
		myLambda.__closure__
	)
	return bound_lambda(**kwargs)

def getCallerGlobalsAndLocalsDict():
	"""Gets the globals and locals of the calling function."""
	frame = inspect.currentframe().f_back
	return {**frame.f_globals, **frame.f_locals}

def getBodyParams(func):
	instructions = dis.get_instructions(func)
	return {instr.argval for instr in instructions if instr.opname in ("LOAD_GLOBAL", "LOAD_NAME", "LOAD_DEREF")}

def passOn(row, func, debug_row=False, env={}):
	
	#print(row)
	row = row.apply(unlistSingletons)
	#	envParams = set(env.keys())
	funcBodyParams = getBodyParams(func)
	funcArgParams = set(func.__code__.co_varnames)
	funcAllParams = funcBodyParams | funcArgParams
	rowAllRelevantParams = set(getColNames(row)) & funcAllParams
	rowParamsToPassToFunc = funcArgParams
	
	# 	if funcArgParams == set(['r','c']):
	# 		breakpoint()
	
	# Check if everything is available
	if not funcArgParams.issubset(rowAllRelevantParams):
		raise Exception("A named function argument was not found in the DataFrame: " + str(list(funcArgParams - rowAllRelevantParams)) + "\n\nPotentially set a breakpoint() in the function being called as there may be an error there. Especially if you are sure that you provided the param in the DataFrame.")
	# 	if not funcAllParams.issubset((envParams | rowAllRelevantParams)):
	# 		raise Exception("Could not find the following name(s) in the DataFrame or provided 'env' (eval scope): " + str(list(funcAllParams - (envParams | rowAllRelevantParams))))
	
	# Add variables to the env from the row that are not passed as function args)
	rowParamsToAddToEnv = (rowAllRelevantParams - funcArgParams)
	if len(rowParamsToAddToEnv) > 0:
		# Create a dict of params from the row to add to the environment for the function
		if isinstance(row[list(rowParamsToAddToEnv)], pd.Series):
			tempDict = row[list(rowParamsToAddToEnv)].to_dict() # to_dict for Series does not accept orient arg
		else:
			tempDict = row[list(rowParamsToAddToEnv)].to_dict(orient='series')
		env = {**env, **tempDict}
	
	if(debug_row==True):
		breakpoint()
	
	ret = runLambdaWithVars(func, env, **row[list(rowParamsToPassToFunc)])
	# 	if not all(row.index==ret.index):
	# 		breakpoint()
	return ret
	# 	if isinstance(ret, pd.Series):
	# 		return ret.tolist()
	# 	else:
	# 		return ret
	
	# 	if len(funcParams)==0 and len(allParams) > 0:
	# 		if isinstance(row[rowParamsToGet], pd.Series):
	# 			tempDict = row[rowParamsToGet].to_dict() # to_dict for Series does not accept orient arg
	# 		else:
	# 			tempDict = row[rowParamsToGet].to_dict(orient='series')
	# 		if(debug_row==True):
	# 			breakpoint()
	# 		return runLambdaWithVars(func, {**env, **tempDict})
	# 	else:
	# 		if set(funcParams).issubset(getColNames(row)) and (set(funcParams) == set(rowParams)):
	# 			if(debug_row==True):
	# 				print(allParams)
	# 				print(funcParams)
	# 				print(rowParams)
	# 				breakpoint()
	# 			return func(**row[funcParams])
	# 		else:
	# 			raise Exception("If specifying function arg names, then Some of the variables used by the function were not found in the dataframe: " + str(list(set(allParams) - set(funcParams))) + "\nPlease specify "

def passOn2(row, func, debug_row=False):
	from inspect import signature
	if(debug_row==True):
		breakpoint()
	funcParams = list(signature(func).parameters.keys())
	row = row.apply(unlistSingletons)
	
	if set(funcParams).issubset(getColNames(row)):
		return func(**row[funcParams])
	else:
		raise Exception("One of the function params was not found in the dataframe: " + str(funcParams))

def unlistSingletons(x):
	if(hasattr(x, '__len__')):
		if(len(x)==1):
			if isinstance(x, pd.Series):
				return x.iloc[0]
			else:
				return x[0]
		else:
			return x
	else:
		return x

def calc(df:pd.DataFrame, by_list=[], merge=False, explode=True, debug_row=False, debug_merge=False, **kwargs):
	
	# Add data.table-like functionality for pandas data.frames.
	# explode T/F - creates new columns based on return value dictionary names
	# merge T/F - either takes the result and returns it (F) or merges it back into the original data.frame (T)
	# kwargs should be a single argument that is a function. The parameter name provided will be the name of the resulting column (unless exploding a dict)
	# Examples:
	# 	data = pd.DataFrame({'g':['a','a','b','b'], 'R':[1,2,3,4], 'C':[5,6,7,8]})
	# 	data = j.calc(data, by_list=['g'], merge=True, explode=True, a=lambda R, C: np.sum(R + C))
	# 	data = j.calc(data, by_list=['g'], merge=True, explode=True, a=lambda R, C: np.sum(R + C))
	# 	data = pd.DataFrame({'g':['a','a','b','b'], 'R':[1,2,3,4], 'C':[5,6,7,8]})
	# 	data
	# 	# Test lambda functions without params
	# 	j.calc(data, by_list=['g'], merge=True, explode=True, a=lambda: np.sum(R + C)) # noqa
	# 	j.calc(data, by_list=['g'], merge=True, explode=True, a=lambda: {'Rs':np.sum(R), 'Cs':np.sum(C)}) # noqa
	# 	j.calc(data, by_list=['g'], merge=False, explode=True, a=lambda: np.sum(R + C)) # noqa
	# 	j.calc(data, by_list=['g'], merge=False, explode=True, a=lambda: {'Rs':np.sum(R), 'Cs':np.sum(C)}) # noqa
	# 	j.calc(data, by_list=['g'], merge=True, explode=False, a=lambda: np.sum(R + C)) # noqa
	# 	j.calc(data, by_list=['g'], merge=True, explode=False, a=lambda: {'Rs':np.sum(R), 'Cs':np.sum(C)}) # noqa
	# 	j.calc(data, by_list=['g'], merge=False, explode=False, a=lambda: np.sum(R + C)) # noqa
	# 	j.calc(data, by_list=['g'], merge=False, explode=False, a=lambda: {'Rs':np.sum(R), 'Cs':np.sum(C)}) # noqa

	# 	j.calc(data, by_list=['g'], merge=True, explode=True, a=lambda R, C: np.sum(R + C))
	# 	j.calc(data, by_list=['g'], merge=True, explode=True, a=lambda R, C: {'Rs':np.sum(R), 'Cs':np.sum(C)})
	# 	j.calc(data, by_list=['g'], merge=False, explode=True, a=lambda R, C: np.sum(R + C))
	# 	j.calc(data, by_list=['g'], merge=False, explode=True, a=lambda R, C: {'Rs':np.sum(R), 'Cs':np.sum(C)})
	# 	j.calc(data, by_list=['g'], merge=True, explode=False, a=lambda R, C: np.sum(R + C))
	# 	j.calc(data, by_list=['g'], merge=True, explode=False, a=lambda R, C: {'Rs':np.sum(R), 'Cs':np.sum(C)})
	# 	j.calc(data, by_list=['g'], merge=False, explode=False, a=lambda R, C: np.sum(R + C))
	# 	j.calc(data, by_list=['g'], merge=False, explode=False, a=lambda R, C: {'Rs':np.sum(R), 'Cs':np.sum(C)})
	# 	df = pd.DataFrame({'group': ['B', 'B', 'A', 'A'], 'val1': [1, 2, 3, 4], 'val2': [5, 6, 7, 8]})
	# 	j.calc(df, ['group'], merge=False, explode=True, a=lambda val1, val2: {'a':np.mean(val1), 'b':np.mean(val2)})
	# 	j.calc(df, ['group'], merge=False, explode=False, a=lambda val1, val2: {'a':np.mean(val1), 'b':np.mean(val2)})
	# 	j.calc(df, ['group'], merge=True, explode=True, a=lambda val1, val2: {'a':np.mean(val1), 'b':np.mean(val2)})
	# 	j.calc(df, ['group'], merge=True, explode=False, a=lambda val1, val2: {'a':np.mean(val1), 'b':np.mean(val2)})
	# 	j.calc(df, ['group'], merge=False, explode=True, a=lambda val1, val2: val1 + val2) # Should throw warning
	# 	j.calc(df, ['group'], merge=False, explode=False, a=lambda val1, val2: val1 + val2)
	# 	j.calc(df, ['group'], merge=True, explode=True, a=lambda val1, val2: val1 + val2) # Should throw warning
	# 	j.calc(df, ['group'], merge=True, explode=False, a=lambda val1, val2: val1 + val2)
	# 	j.calc(df, [], merge=False, explode=True, c=lambda val1, val2: {'a':np.mean(val1), 'b':np.mean(val2)})
	# 	j.calc(df, [], merge=False, explode=False, c=lambda val1, val2: {'a':np.mean(val1), 'b':np.mean(val2)})
	# 	j.calc(df, [], merge=True, explode=True, a=lambda val1, val2: {'a':np.mean(val1), 'b':np.mean(val2)})
	# 	j.calc(df, [], merge=True, explode=False, a=lambda val1, val2: {'a':np.mean(val1), 'b':np.mean(val2)})
	# 	j.calc(df, [], merge=False, explode=True, a=lambda val1, val2: val1 + val2)
	# 	j.calc(df, [], merge=False, explode=False, a=lambda val1, val2: val1 + val2)
	# 	j.calc(df, [], merge=True, explode=True, a=lambda val1, val2: val1 + val2)
	# 	j.calc(df, [], merge=True, explode=False, a=lambda val1, val2: val1 + val2)
	# 	j.calc(df, ['group','val1'], merge=False, explode=True, a=lambda val1, val2: {'a':np.mean(val1), 'b':np.mean(val2)})
	# 	j.calc(df, ['group','val1'], merge=False, explode=False, a=lambda val1, val2: {'a':np.mean(val1), 'b':np.mean(val2)})
	# 	j.calc(df, ['group','val1'], merge=True, explode=True, a=lambda val1, val2: {'a':np.mean(val1), 'b':np.mean(val2)})
	# 	j.calc(df, ['group','val1'], merge=True, explode=False, a=lambda val1, val2: {'a':np.mean(val1), 'b':np.mean(val2)})
	# 	j.calc(df, ['group','val1'], merge=False, explode=True, a=lambda val1, val2: val1 + val2) 
	# 	j.calc(df, ['group','val1'], merge=False, explode=False, a=lambda val1, val2: val1 + val2)
	# 	j.calc(df, ['group','val1'], merge=True, explode=True, a=lambda val1, val2: val1 + val2)
	# 	j.calc(df, ['group','val1'], merge=True, explode=False, a=lambda val1, val2: val1 + val2)
	# 	j.calc(df, ['group','val1'], a=lambda val1, val2: [pd.DataFrame({'b':j.seq(val1, val1+1), 'c':j.seq(val2, val2+1)})])
	# 	j.calc(df, ['group','val1'], explode=False, a=lambda val1, val2: [pd.DataFrame({'b':j.seq(val1, val1+1), 'c':j.seq(val2, val2+1)})])
	# 	j.calc(df, ['group','val1'], a=lambda val1, val2: pd.DataFrame({'b':j.seq(val1, val1+1), 'c':j.seq(val2, val2+1)}))
	# 	j.calc(df, ['group','val1'], merge=True, a=lambda val1, val2: pd.DataFrame({'b':j.seq(val1, val1+1), 'c':j.seq(val2, val2+1)}))
	# 	temp = j.calc(df, ['group','val1'], merge=True, explode=True, a=lambda val1, val2: {'b':j.seq(val1, val1+1), 'c':j.seq(val2, val2+1)})
	# 	temp
	# 	temp.explode(['b','c'])
	# 	data = pd.DataFrame({'g':['b','b','a','a'], 'R':[1,2,3,4], 'C':[5,6,7,8]})
	# 	j.calc(data, by_list=[], a=lambda R, C: {'a':R-C, 'b':R+C}, merge=True, explode=True)
	# 	j.calc(data, by_list=[], a=lambda R, C: {'a':R-C, 'b':R+C}, merge=False, explode=True)
	# 	j.calc(data, by_list=['g','R'], a=lambda R, C: {'a':R-C, 'b':R+C}, merge=True, explode=True)
	# 	j.calc(data, by_list=['g'], a=lambda R, C: {'a':R-C, 'b':R+C}, merge=True, explode=True)
	# 	j.calc(data, by_list=['g'], a=lambda R, C: {'a':R-C, 'b':R+C}, merge=False, explode=True)
	
	if len(kwargs) > 1:
		raise Exception('This function only accepts a single function argument (e.g., a=lambda x: x+1). Too many args provided')
	
	funcName = next(iter(kwargs))
	
	frame = inspect.currentframe().f_back
	env = {**frame.f_globals, **frame.f_locals}
	
	def normalizeSeriesItemToNpArrayOrListOrSingleValue(x):
		if(hasattr(x, '__len__')):
			if(len(x)==1):
				if isinstance(x, pd.Series):
					x = x.iloc[0]
				elif isinstance(x, list):
						x = x[0]
				#else:
					# Do nothing
		# Else has length greater than 1 or no len attribute
		if isinstance(x, np.ndarray):
			return x
		if isinstance(x, pd.Series):
			x = x.to_list()
		if isinstance(x, dict):
			# Then it is a dict and we should look inside to convert any Series to Lists
			for key, val in x.items():
				if type(x[key])==pd.Series:
					return pd.DataFrame(x)
				else:
					temp = x[key]
					if(hasattr(temp, '__len__')): # Else don't do anything to x
						if(len(temp)==1): # Else don't do anything to x
							if isinstance(x, pd.Series):
								x = x.iloc[0]
							else:
								x = x[0]
			return x
		return x		
	
	# Reset the index of the incoming df to be able to match the result index properly
	# breakpoint()
	df = df.reset_index(drop=True)

	n = len(df)
	if len(by_list)==0:
		print(f"Calculating {n} groups")
		temp = passOn(df, kwargs[funcName], debug_row=debug_row, env=env)
		df2 = pd.Series(temp.to_list() if hasattr(temp, 'to_list') else [temp]) # need "to_list" to handle both Series and np.array and "[]" to handle dict.
	else:
		grouped = df.groupby(by_list)
		n = grouped.ngroups
		print(f"Calculating {n} groups")
		df2 = grouped.apply(lambda groupSeries: passOn(groupSeries, kwargs[funcName], debug_row=debug_row, env=env))
		
	
	
	if df2.empty:
		return
	
	if isinstance(df2, pd.Series):
		df2 = df2.rename(funcName)
		df2 = df2.apply(lambda x: normalizeSeriesItemToNpArrayOrListOrSingleValue(x))
		if len(df2)==1 and isinstance(df2.iloc[0], pd.DataFrame):
			df2 = df2.iloc[0] # Unwrap DataFrame from singleton Series
	#df2.transform(lambda x: normalizeSeriesItemToNpArrayListOrSingleValue(x))
	
	df2 = df2.reset_index(level=by_list)
	# 	if len(df2) > n and isinstance(df2, pd.Series):
	# 		df2 = df2.reset_index(level=by_list)
	# 		# If df2 is a Series length indicates that multiple rows were created per row of df, then aggregate values into lists to compress back to a single row
	# 		# Then the function returned multiple values per row and should be aggregated into a list
	# 		# df2 = df2.reset_index(level=list(range(len(by_list)))).groupby(by_list).apply(lambda x: list(x[funcName]))
	# 		# df2 = df2.rename(funcName) # Add the name so that upon merging, or resetting, the name becomes the column name
	# 		# df2 = df2.reset_index(level=list(range(len(by_list))))
	# 	else: # isinstance(df2, pd.DataFrame):
	# 		df2 = df2.reset_index(level=list(range(len(by_list))))
	
	# At this point the results are saved in a column called funcName
	# If desired, try to explode the object that is contained in each row into multiple columns
	# For dicts, use pd.json_normalize only 1 level to preserve underlying structures.
	#  For DataFrames, convert to dict and explode one level with pd.json_normalize
	# Exploding lists doesn't allow column names to be inferred and therefore are left as lists.
	# If exploding lists is desired, use DataFrame.explode on explicit columns returned from this function to 
	if explode and funcName in df2.columns: # Can only explode results in column funcName (doesn't occur for functions that return DataFrames)
		if any(df2[funcName].apply(lambda x: isinstance(x, dict))):
			df2 = df2.drop(funcName, axis=1).join(pd.json_normalize(df2[funcName], max_level=0))
		elif any(df2[funcName].apply(lambda x: isinstance(x, pd.DataFrame))):
			df2 = df2.drop(funcName, axis=1).join(pd.json_normalize(df2[funcName].transform(lambda x: x.to_dict(orient='list')), max_level=0))
		elif any(df2[funcName].apply(lambda x: isinstance(x, (list, np.ndarray)))):
			df2 = df2.explode(funcName).reset_index(drop=True) # drop prevents new 'index' column from being created
	
	# If desired, merge the result back into df, using by_list as keys if possible
	if merge:
		if debug_merge:
			breakpoint()
		
		df = df[getColNames(df, to_omit=[funcName])] # Remove original columns if being overwritten
		if len(by_list)==0:
			if len(df2) == 1:
				# Then copy this value to all rows of df
				dfb = df.copy()
				dfb['___temp___'] = 0
				ret = dfb.join(df2, on='___temp___').drop('___temp___', axis=1)
			else:
				# Else try to merge based upon indicies (i.e., 1:1 mapping from df to df2)
				ret = df.merge(df2, left_index=True, right_index=True)
		else:
			df2 = df2.sort_index()
			if (len(df) == len(df2)) and (n < len(df)) and df[by_list].equals(df2[by_list]):
				# Then the by_list does not provide a 1:1 way to merge the tables. So resort to index
				print(f"Only {n} groups in result of {len(df2)} rows, so merging on index.")
				ret = df.merge(df2, left_index=True, right_index=True)
				ret = ret.drop(columns=[col + '_y' for col in by_list]).rename(columns=dict(zip([name + '_x' for name in by_list], by_list)))
			else:
				ret = df.merge(df2, on=by_list)
	else:
		# Try to return just the resulting DataFrame
		if type(df2)==pd.Series:
			# We need to "ungroup" the Series result by resetting the index back the same number of levels that it was grouped
			ret = df2.reset_index(level=list(range(len(by_list))))
		else:
			# Just return the DataFrame
			ret = df2
	return ret


def plot(df, plot_func, xcol, ycol, font_scale=1, row=None, col=None, layer=1, legend_args={}, sns_context='paper', sns_style='ticks', height=5, aspect=5.0/4.0, dpi=100, **kwargs):
	warnings.filterwarnings("ignore", category=UserWarning, message="Ignoring `palette` because no `hue` variable has been assigned.")
	if layer <= 1:
		sns.set_context(sns_context, font_scale=font_scale)
		sns.set_style(sns_style)
		setParam('plots', sns.FacetGrid(df, col=col, row=row, margin_titles=True, height=height, aspect=aspect))
	else:
		kwargs.update(dict(zorder=layer))
	
	hue = kwargs.get('hue')
	style = kwargs.get('style')
	
	# Set some defaults if not defined
	defaults = dict(
		palette=None if (hue is None) else list(reversed(sns.color_palette(palette='viridis', n_colors=pd.Series(df[hue]).nunique()))),
	)
	if plot_func is sns.scatterplot:
		defaults.update(dict(edgecolor='none'))
	defaults.update(kwargs) # update with user provided args
	kwargs = defaults # assign it all back to kwargs
	
	getParam('plots').map_dataframe(plot_func, x=xcol, y=ycol, **kwargs)
	if layer == 1:
		plt.gcf().set_dpi(dpi)
	
	# Add the legend last because that reorganizes elements to lay them out properly
	if legend_args is not None:
		title = ''
		if ((hue is not None) and (len(set(df[hue])) > 0)) or (legend_args is not None):
			title = hue
		if ((style is not None) and (len(set(df['style'])) > 0)):
			title = title + ':' + style
		if getParam('plots').legend is not None:
			title = getParam('plots').legend.get_title().get_text() + ':' + title
			getParam('plots').legend.remove()
		final_legend_args = dict(title=title) # baseline args
		final_legend_args.update(legend_args) # user args that take precedent
		getParam('plots').add_legend(**final_legend_args)

def adjustGridRowLabels(rotation=0, valueOnly=True, align='center', fontsize=['medium','large','x-large','xx-large','small','x-small','xx-small',], **kwargs):
	
	if isinstance(fontsize, list):
		fontsize=fontsize[0]
	# Iterate thorugh each axis
	for ax in getParam('plots').axes.flat:
		if ax.texts:
			# This contains the right ylabel text
			txt = ax.texts[0]
			ax.text(txt.get_unitless_position()[0], txt.get_unitless_position()[1],
			   txt.get_text().split('=')[1] if valueOnly else txt.get_text(),
			   transform=ax.transAxes,
			   va=align,
			   fontsize=fontsize,
			   rotation=rotation,
			   **kwargs)
	        # Remove the original text
			ax.texts[0].remove()
	
def adjustGridColLabels(rotation=0, valueOnly=True, align='center', fontsize=['medium','large','x-large','xx-large','small','x-small','xx-small',], **kwargs):
	
	if isinstance(fontsize, list):
		fontsize=fontsize[0]
	# Iterate thorugh each axis
	for ax in getParam('plots').axes.flat:
		# Make title more human-readable and larger
		if ax.get_title():
			ax.set_title(ax.get_title().split('=')[1],
				fontsize=fontsize,
				ha=align,
				**kwargs)

def adjustGridLabels(rotation=0, valueOnly=True, align='center', fontsize=['medium','large','x-large','xx-large','small','x-small','xx-small',], **kwargs):
	adjustGridRowLabels(rotation=rotation, valueOnly=valueOnly, align=align, fontsize=fontsize, **kwargs)
	adjustGridColLabels(rotation=rotation, valueOnly=valueOnly, align=align, fontsize=fontsize, **kwargs)


def __apply_pd__(df, assignTo, func, axis=1, result_type='expand', explode=True, chunk=False, debug=False):
	
	if(debug==True):
		breakpoint()
	args = inspect.getfullargspec(func).args
	if(not allAinB(args, list(df.columns))):
		raise Exception(f"The function parameters do not all exist as column names in the provided DataFrame.\nFunction Params: \n{args}\n\nColumns: {list(df.columns)}")
	
	if((assignTo is not None) and (not isinstance(assignTo, list))):
		assignTo = [assignTo]
	temp = pd.DataFrame(df[args].apply((lambda row: passOn(row, func, debug_row=False, myGlobals=globals())), axis=axis, result_type=result_type))
	if(assignTo is not None):
		temp.rename(columns=dict(zip(seq(0,len(assignTo)-1), assignTo)), inplace=True)
	if(chunk==False):
		if(assignTo is None):
			assignTo = list(temp.columns)
		df[assignTo] = temp
		temp = df
	bler = temp.apply(func=lambda x: x.apply(lambda x: isinstance(x, list)), axis=0).apply(any, axis=0)
	maxListLength = np.max(temp.apply(func=lambda x: x.apply(lambda x: len(x) if hasattr(x, '__len__') else 0), axis=0).apply(np.max, axis=0))
	toExplode = list(bler[bler==True].index)
	if(maxListLength == 1 or (len(toExplode) > 0 and explode==True)):
		ret = temp.explode(toExplode)
	else:
		ret = temp
	ret.reset_index(inplace=True)
	return ret
	# if(chunk==True):
	#	 temp = pd.DataFrame(df[list(func.__code__.co_varnames)].apply((lambda row: passOn(row, func)), axis=axis, result_type=result_type))
	#	 if(assignTo is not None):
	#		 temp.rename(columns=dict(zip(j.seq(0,len(assignTo)-1), assignTo)), inplace=True)
	#	 if(chunk==False):
	#		 df[assignTo] = temp
	#	 bler = temp.apply(func=lambda x: x.apply(lambda x: isinstance(x, np.ndarray) | isinstance(x, list)), axis=0).apply(any, axis=0)
	#	 toExplode = list(bler[bler==True].index)
	#	 print(toExplode)
	#	 if(len(toExplode) > 0 and explode==True):
	#		 ret = temp.explode(toExplode)
	#	 else:
	#		 ret = temp
	#	 ret.reset_index(inplace=True)
	#	 return ret
	# else:
	#	 df[assignTo] = pd.DataFrame(df[list(func.__code__.co_varnames)].apply((lambda row: passOn(row, func)), axis=axis, result_type=result_type))
	#	 bler = df.apply(func=lambda x: x.apply(lambda x: isinstance(x, np.ndarray) | isinstance(x, list)), axis=0).apply(any, axis=0)
	#	 toExplode = list(bler[bler==True].index)
	#	 if(len(toExplode) > 0 and explode==True):
	#		 ret = df.explode(toExplode)
	#	 else:
	#		 ret = df
	#	 ret.reset_index(inplace=True)
	#	 return ret

def allAinB(listA, listB):
	"""
	

	Parameters
	----------
	listA : TYPE
		list.
	listB : TYPE
		list.

	Returns
	-------
	TYPE
		bool.
		Whether all items in listA exist in listB

	"""
	return all(item in listB for item in listB)

def normalize(profile):
	if not isinstance(profile, np.ndarray):
		profile = np.asarray(profile)
	return (profile-np.min(profile))/(np.max(profile)-np.min(profile))

def rollingMedian(x, window_size=3, pos='center', pad_first_last=True):
	# Position can be 'center', 'left', or 'right'
	rolling_view = np.lib.stride_tricks.sliding_window_view(x, window_shape=window_size)
	ret = np.median(rolling_view, axis=1)
	
	if pad_first_last :
		padding = (ret[0], ret[-1])
	else:
		padding = (np.nan, np.nan)
	
	if pos=='left':
		ret = np.pad(ret, (window_size-1,0), mode='constant', constant_values=padding)
	elif pos=='right':
		ret = np.pad(ret, (0,window_size-1), mode='constant', constant_values=padding)
	else:
		ret = np.pad(ret, ((window_size//2)-(1-window_size%2), window_size//2), mode='constant', constant_values=padding)
	return ret

def suppressNoise(x, medianWindowWidth=3, noiseLevel=1, suppressionFactor=1, pos='center', pad_first_last=True):
	# Example: 
	# plot(-200:200, suppressNoise(seq(-200:200), noise.level = 100, suppression.factor = 20), type='l')
	# abline(a=0, b=1)
	# abline(h=0)
	
	ret = np.sign(x)*(np.abs(x)/noiseLevel)**vMax(1, ((1-2*(suppressionFactor-1)/2)+2*(suppressionFactor-1)/(1+(x/noiseLevel)**2)))
	if medianWindowWidth < 1:
		raise Exception('medianWindowWidth must be > 0')
	if medianWindowWidth > len(x):
		raise Exception('Window width is wider than length of data.')
	else:
		ret = rollingMedian(ret, window_size=medianWindowWidth, pos=pos, pad_first_last=pad_first_last)
	
	ret = ret*noiseLevel
	return ret

# class RepeatedTimer(object):
# 	def __init__(self, interval, duration, function, includeStreamlitContext, *args, **kwargs):
# 		self._timer = None
# 		self.interval = interval
# 		self.function = function
# 		self.args = args
# 		self.kwargs = kwargs
# 		self.is_running = False
# 		self.start_time = None
# 		self.next_time = None
# 		self.end_time = None
# 		self.duration = duration
# 		self.includeStreamlitContext = includeStreamlitContext
# 		# self.start()
# 	
# 	def _run(self):
# 		self.is_running = False
# 		self.start()
# 		self.function(*self.args, **self.kwargs)
# 		# hello('World', self.end_time-self.start_time, self.next_call-self.start_time)
# 	
# 	def start(self):
# 		if not self.is_running:
# 			if self.start_time is None:
# 				self.start_time = time.time()
# 				self.next_time = self.start_time
# 				self.end_time = self.start_time + self.duration
# 			if time.time() <= (self.end_time+0.1): # Add 0.1 s for some wiggle room to be sure to capture the last frame
# 				self.next_time += self.interval
# 				self._timer = threading.Timer(self.next_time - time.time(), self._run)
# 				if self.includeStreamlitContext:
# 					add_script_run_ctx(self._timer)
# 				self._timer.start()
# 				self.is_running = True
# 	
# 	def stop(self):
# 		self.start_time = None
# 		self.end_time = None
# 		self._timer.cancel()
# 		self.is_running = False

# def hello(name, total=5, itr=1):
# 	print('Hello {} - {} - {}!'.format(str(name), str(total), str(itr)))
# import jbase as j
# rt = j.RepeatedTimer(1,5,print,False,'myWords')
