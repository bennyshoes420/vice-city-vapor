#!/usr/bin/env python3
"""ps5-mvfg: apps/mvfg/layout.py with MVFG_MAIN=1 (the main builds' app: slug mvfg_main, payload ps5_mvfg_main)."""
import os, runpy
os.environ['MVFG_MAIN'] = '1'
runpy.run_path(os.path.join(os.path.dirname(os.path.abspath(__file__)), '../mvfg/layout.py'), run_name='__main__')
