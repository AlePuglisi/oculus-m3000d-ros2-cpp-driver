
"""@file
@brief oculus_python.utils: fan image rendering of pings and video export through ffmpeg.

@author ENSTA Bretagne Robotics, Pierre Narvor (original oculus_driver library,
        https://github.com/ENSTABretagneRobotics/oculus_driver); kept in the Barreleye payload by
        Alessandro Puglisi (2026)

@copyright GNU General Public License v3 or later, as the rest of the oculus_driver library
           (Copyright (C) 2020 ENSTA-Bretagne); this file carries no notice of its own.
"""

import subprocess
import numpy as np
import matplotlib.cm as colormaps

class PingRenderer:
    """@brief Renders pings as Cartesian fan images by nearest-neighbour lookup.

    The pixel to (range, beam) lookup is computed once and recomputed only when the master mode or
    the range changes. The sonar is at the bottom center of the image.
    """

    def __init__(self, height=720, width=-1):
        """@brief Create the renderer (the geometry is computed on the first ping).

        @param height Image height [px].
        @param width Image width [px]; negative: from the fan aspect ratio.
        """
        
        ## Image height [px].
        self.height = height
        ## Image width [px] (set on the first ping if negative).
        self.width  = width

        ## Master mode of the current geometry (None before the first ping).
        self.masterMode = None
        ## Range of the current geometry [m].
        self.range      = None
        ## Fan aperture [rad].
        self.aperture   = None
        ## Beam bearings [rad].
        self.bearings   = None

    def needs_geometry_update(self, msg):
        """@brief Check whether the lookup must be recomputed for a ping.

        @param msg PingMessage.
        @return True on the first ping or when the master mode or range changed.
        """
        if self.masterMode is None:
            return True
        if msg.master_mode() != self.masterMode or msg.range() != self.range:
            return True
        return False

    def update_geometry(self, msg):
        """@brief Recompute the pixel to (range, beam) lookup if needed.

        @param msg PingMessage giving the bearings, master mode and range.
        """
        if not self.needs_geometry_update(msg):
            return

        self.bearings   = (0.01*np.pi/180.0)*np.array(msg.bearing_data())
        self.masterMode = msg.master_mode()
        self.range      = msg.range()
        self.aperture   = self.bearings[-1] - self.bearings[0]

        pingAspect = 2.0*np.sin(self.bearings[-1])
        if self.width < 0:
            self.width = int(self.height*pingAspect)
        renderAspect = self.width / self.height
        
        x = []
        y = []
        if pingAspect <= renderAspect:
            resolution = self.range / (self.height - 1)
            xmax = 0.5 * self.width * resolution
            x = np.linspace(-xmax,xmax,self.width)
            y = np.linspace(0, self.range, self.height)
        else:
            xmax = self.range*np.sin(self.bearings[-1])
            x = np.linspace(-xmax, xmax, self.width)
            resolution = 2*xmax / (self.width - 1)

            yspan = self.range * pingAspect / renderAspect
            ymin  = -0.5*(yspan - self.range)
            ymax  = ymin + yspan
            y = np.linspace(ymin, ymax, self.height)
        
        X,Y = np.meshgrid(x, y, indexing='xy')

        b = np.arctan2(X, Y)
        r = np.sqrt(X**2 + Y**2)

        ## Mask of the pixels inside the fan.
        self.insideFan = r < self.range
        self.insideFan = np.logical_and(self.insideFan, r > 0)
        self.insideFan = np.logical_and(self.insideFan, np.abs(b) < 0.5*self.aperture)

        ## Range index of each pixel inside the fan.
        self.rangeIndexes = ((msg.range_count()   - 1)
                          * (r[self.insideFan] / self.range)).astype(int)
        ## Beam index of each pixel inside the fan.
        self.bearingIndexes = np.interp(
            b[self.insideFan], self.bearings,
            np.linspace(0, len(self.bearings) - 1, len(self.bearings))).astype(int)


    def render(self, msg, img=None):
        """@brief Render one ping (divided by the square root of the gains if present).

        @param msg PingMessage.
        @param img Output float32 image of shape (height, width), or None to allocate one.
        @return The image; pixels outside the fan are left unchanged (0 when allocated here).
        """

        self.update_geometry(msg)

        if img is None:
            img = np.zeros([self.height, self.width], dtype=np.float32)

        pingData = np.array(msg.ping_data()).astype(np.float32)
        if msg.has_gains():
            pingData /= np.sqrt(np.array(msg.gains()))[:,np.newaxis]

        img[self.insideFan] = pingData[self.rangeIndexes, self.bearingIndexes]

        return img


# this class needs ffmpeg to be installed
class VideoEncoder:
    """@brief Encodes rendered pings into an H.264 video by piping RGBA frames to ffmpeg.

    Needs the `ffmpeg` executable.
    """
    
    def __init__(self, videoPath="output.mp4", frameShape=[1280,720], frameRate=10):
        """@brief Start ffmpeg and create the ping renderer.

        @param videoPath Output video file.
        @param frameShape Frame size [width, height] in pixels.
        @param frameRate Input frame rate [frame/s].
        """
        ## Output video file.
        self.path       = videoPath
        ## Frame size [width, height].
        self.frameShape = frameShape
        ## Colormap applied to the normalised ping image (viridis).
        self.colormap   = colormaps.get_cmap('viridis')
        ## RGBA frame buffer.
        self.imageData  = np.empty([frameShape[1], frameShape[0],4], dtype=np.uint8)

        # self.encoder = sh.Command("ffmpeg")
        # self.arguments = ("-y -f rawvideo -pix_fmt argb -s "
        #                + str(frameShape[0]) + 'x' + str(frameShape[1]) 
        #                + " -r " + str(frameRate)
        #                + " -i - -c:v libx264 -profile:v baseline"
        #                + " -level:v 3 -b:v 2500 -an out_vid.h264").split()
        # for arg in self.arguments:
        #     self.encoder = self.encoder.bake(arg)

        # self.command = ("ffmpeg -y"
        #                + " -f rawvideo -pix_fmt argb"
        #                + " -s " + str(frameShape[0]) + 'x' + str(frameShape[1]) 
        #                + " -r " + str(frameRate)
        #                + " -i - -c:v libx264 -profile:v baseline"
        #                + " -pix_fmt yuv420p"
        #                + " -level:v 3 -b:v 2500 -an out_vid.h264")
        ## ffmpeg command line.
        self.command = ("ffmpeg"
                       + " -f rawvideo -pix_fmt rgba"
                       + " -s " + str(frameShape[0]) + 'x' + str(frameShape[1]) 
                       + " -r " + str(frameRate)
                       + " -i - -c:v libx264 -vf fps=10"
                       + " -pix_fmt yuv420p"
                       + " " + self.path)
        print("Encoder command : '" + self.command + "'", flush=True)
        ## ffmpeg process (frames written to its stdin).
        self.encoder = subprocess.Popen(self.command, shell=True,
                                        stdin=subprocess.PIPE)
        ## Ping renderer at the frame size.
        self.renderer = PingRenderer(frameShape[1], frameShape[0])
        print("Video encoder ready")

    def add_ping(self, msg):
        """@brief Render a ping, normalise it to its min..max, colour it and add it as a frame.

        @param msg PingMessage.
        """
        img = self.renderer.render(msg)
        m = np.min(img.ravel())
        M = np.max(img.ravel())
        self.imageData[:] = 255*self.colormap((img - m) / (M - m))
        self.add_frame(self.imageData)

    def add_frame(self, img):
        """@brief Write one RGBA frame to ffmpeg.

        @param img uint8 array of shape (height, width, 4).
        """
        self.encoder.stdin.write(img.tobytes())

    def finish(self):
        """@brief Terminate the ffmpeg shell process (stdin is not closed first: the end of the video may be lost)."""
        self.encoder.terminate()
