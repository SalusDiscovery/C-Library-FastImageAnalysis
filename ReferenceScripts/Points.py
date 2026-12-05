#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""
Created on Wed Jul  5 15:43:04 2023

@author: jwarrick
"""

import jbase as j
import math
import numpy as np
import pandas as pd
import skimage

def translate(r, c, dx, dy):
    """
    Parameters
    ----------
    r : numpy array
        Image row locations (skimage notation)
    c : numpy array
        Image col locations (skimage notation)
    dx : float
        translation in x direction (positive col direction)
    dy : float
        Translation in y direction (negative row direction).

    Returns
    -------
    qr : numpy array
        Translated row coordinates.
    qc : TYPE
        Translated col coordinates.

    """
    qr = np.add(r, -float(dy))
    qc = np.add(c,  float(dx))
    return qr, qc

def rotate(r, c, angle):
    """

    Parameters
    ----------
    r : numpy array
        Image row locations (skimage notation)
    c : numpy array
        Image col locations (skimage notation)
    angle : float
        Degrees of rotation in CCW direction (unit circle notation)

    Returns
    -------
    qr : numpy array
        Rotated row coordinates.
    qc : numpy array
        Rotated col coordinates.

    """

    rad = float(angle)*math.pi/180.0;
    qc = c*math.cos(rad) + r*math.sin(rad)
    qr = c*math.sin(rad) - r*math.cos(rad)
    return -1*qr, qc

def getXY(r, c, dim):
    """
    Parameters
    ----------
    r : numpy array
        Image row locations (skimage notation)
    c : numpy array
        Image col locations (skimage notation)
    dim : tuple
        Dimension of image as returned from numpy.shape

    Returns
    -------
    x : numpy array
        col converted x coordinates
    y : numpy array
        row converted to y coordinates
    """
    return c, np.multiply(r, -1)

def getTubeLocs(tlx, tly, brx, bry):
    """
    Parameters
    ----------
    tlx : float
        x position of the top left tube in the image
    tly : float
        y position of the top left tube in the image
    brx : float
        x position of the bottom right tube in the image
    bry : float
        y position of the bottom right tube in the image

    Returns
    -------
    tubes : pandas DataFrame
        Columns of R, C, r, c represent Array Row, Array Col, image row, image col
    dTheta : float
        Angle that the array is rotate in radians
    """
    
    nr = 4
    nc = 3
    dimx = 70.0;
    dimy = 96.0;
    O = float(brx)-float(tlx)
    A = float(bry)-float(tly)
    H = math.sqrt(O*O+A*A)
    expectedTheta = math.atan(dimx/dimy)
    expectedO = H*math.sin(expectedTheta)
    expectedA = H*math.cos(expectedTheta)
    dTheta = math.atan(O/A)-expectedTheta
    
    # Create the array at top left
    tubes = pd.concat([j.expand_grid(R=j.seq(0,nr-1), C=j.seq(0,nc-1)),
                     j.expand_grid(r=j.seq(0,expectedA,length=nr), c=j.seq(0,expectedO,length=nc))], 
                    axis=1)
    
    # Rotate to account for camera angle
    tubes['r'], tubes['c'] = rotate(tubes['r'], tubes['c'], 180*dTheta/math.pi)
    
    # Translate so top left and bottom right tube centers are where they were measured to be
    tubes['r'] = tubes['r'] + tly
    tubes['c'] = tubes['c'] + tlx
    tubes['pid'] = j.seq(1,len(tubes))
    
    return tubes, dTheta


def makeMask(tlx=100, tly=100, brx=100+700/2, bry=100+960/2, shape=(1200,1200), spacerTheta_deg=0.0, OD=125.0, ID=70.0):
    tubes, dTheta = getTubeLocs(tlx, tly, brx, bry)
    mask = np.zeros(shape)
    ret = j.apply_pd(tubes, func=lambda pid, r, c: drawWells(mask, well_id=pid, r=r, c=c, OD=OD, ID=ID, dTheta_rad=dTheta, spacerTheta_deg=spacerTheta_deg), by=['R','C'], assignTo='well0')
    return ret, mask

def drawWells(mask, well_id=1, r=100.0, c=100.0, OD=125.0, ID=70.0, dTheta_rad=0.0, spacerTheta_deg=5.0):
    circ_rr, circ_cc = skimage.draw.ellipse(r, c, OD/2.0, OD/2.0)
    wells = pd.DataFrame({'rr':circ_rr, 'cc':circ_cc})
    wells['r'] = np.sqrt(np.power(np.float32(wells['rr'])-r,2) + np.power(np.float32(wells['cc'])-c,2))
    wells['theta'] = np.arctan2(-1*(np.float32(wells['rr'])-r),(np.float32(wells['cc'])-c))
    well0 = (well_id-1)*6
    wells = wells[wells['r'] > ID/2.0]
    wells['label'] = getSectorForTheta(theta=wells['theta'], dTheta_rad=dTheta_rad, spacerTheta_deg=spacerTheta_deg)
    newLabels = wells['label'].copy()
    temp = newLabels > 0
    newLabels.loc[temp] += well0
    wells['label'] = newLabels
    wells = wells[(wells['rr'] >= 0) & (wells['cc'] >= 0) & (wells['rr'] < mask.shape[0]) & (wells['cc'] < mask.shape[1])]
    mask[wells['rr'], wells['cc']] = wells['label']
    return np.min(wells['label'][wells['label']>0])

def getSectorForTheta(theta, dTheta_rad=0.0, spacerTheta_deg=5.0):
    """
    import matplotlib.pyplot as plt
    import jbase as j
    import numpy as np
    plt.plot((math.pi/180.0)*np.array(j.seq(0,360)), getSectorForTheta((math.pi/180.0)*np.array(j.seq(0,360))))
    """
    theta = np.array(theta)
    n = np.where(theta-dTheta_rad == 0, 1, np.int64(((np.ceil(np.abs(theta-dTheta_rad)/(math.pi/3)) - 1) % 6) + 1))
    # if(theta-dTheta_rad == 0):
    #     n = 1
    # else:
    #     n = ((math.ceil(abs(theta-dTheta_rad)/(math.pi/3)) - 1) % 6) + 1
        
    space = 180*np.abs((np.abs(theta-dTheta_rad) % (math.pi/3))-math.pi/3)/math.pi
    space = np.minimum(space, 60.0-space)
    
    n[theta-dTheta_rad >= 0] = np.where(space[theta-dTheta_rad >= 0] > spacerTheta_deg/2.0, [[6,5,4,3,2,1][i] for i in (n[theta-dTheta_rad >= 0]-1)], 0)
    n[theta-dTheta_rad < 0] = np.where(space[theta-dTheta_rad < 0] > spacerTheta_deg/2.0, n[theta-dTheta_rad < 0], 0)
    return n

# dTh = -30
# angles = np.array(j.seq(0,360))
# stops = np.array(j.seq(0+dTh,360+dTh,60))
# x = np.concatenate((angles, stops), axis=0)
# y1 = getSectorForTheta(angles*math.pi/180.0, dTheta_rad=dTh*math.pi/180, spacerTheta_deg=20)
# y2 = np.array([0.2]*len(stops))
# y = np.concatenate((y1, y2), axis=0)
# plt.plot(x, y, 'b+')


# tubes, mask = makeMask(tlx=100, tly=100, brx=500, bry=600, shape=(600,1000), spacerTheta_deg=20.0)

# plt.imshow(np.int8(mask), cmap='nipy_spectral')


    


