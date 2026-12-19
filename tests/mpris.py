# HippoPlayer for Linux
# Copyright (C) 2026 HippoPlayer contributors
#
# This program is free software; you can redistribute it and/or modify
# it under the terms of the GNU General Public License as published by
# the Free Software Foundation; either version 2 of the License, or
# (at your option) any later version.
#
# This program is distributed in the hope that it will be useful,
# but WITHOUT ANY WARRANTY; without even the implied warranty of
# MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
# GNU General Public License for more details.
#
# You should have received a copy of the GNU General Public License along
# with this program; if not, write to the Free Software Foundation, Inc.,
# 51 Franklin Street, Fifth Floor, Boston, MA 02110-1301 USA.
#
# Portions adapted from HippoPlayer by Kari-Pekka Koljonen remain under
# the MIT notice in assets/LICENSE.md.
import subprocess as sp,sys
from pathlib import Path
name='org.mpris.MediaPlayer2.hippoplayer'
app=sp.Popen([sys.argv[1]])
try:
 sp.run(['gdbus','wait','--session','--timeout','5',name],check=True)
 def call(method,*args):
  return sp.check_output(['gdbus','call','--session','--dest',name,'--object-path','/org/mpris/MediaPlayer2','--method',method,*args],text=True,timeout=5)
 player='org.mpris.MediaPlayer2.Player'
 props='org.freedesktop.DBus.Properties'
 print(call(props+'.GetAll',player))
 call(props+'.Set',player,'Volume','<0.0>')
 call(player+'.OpenUri',Path(__file__).resolve().with_name('test.mod').as_uri())
 for cmd,expected in [('Pause','Paused'),('Play','Playing'),('Stop','Stopped')]:
  call(player+'.'+cmd)
  value=call(props+'.Get',player,'PlaybackStatus')
  print(value)
  assert expected in value
 call('org.mpris.MediaPlayer2.Quit')
 assert app.wait(timeout=5)==0
finally:
 if app.poll() is None:app.terminate()
