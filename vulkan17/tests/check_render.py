#!/usr/bin/env python3
import pathlib,sys
p=pathlib.Path(sys.argv[1]);magic,dims,maxval,data=p.read_bytes().split(b'\n',3);w,h=map(int,dims.split());assert magic==b'P6' and maxval==b'255' and (w,h)==(1280,800) and len(data)==w*h*3
def pixel(x,y):
    i=(int((1-y)*h/2)*w+int((x+1)*w/2))*3;return tuple(data[i:i+3])
def near(actual,expected):assert all(abs(a-b)<=4 for a,b in zip(actual,expected)),(actual,expected)
near(pixel(0,0),(40,100,40));near(pixel(-.6,0),(200,30,20));near(pixel(-.2,0),(90,120,40));near(pixel(.4,0),(80,90,110));near(pixel(.97,0),(26,38,51))
print('Native rendered pixels: background, opaque, cutout, depth occlusion, alpha and additive PASS')
