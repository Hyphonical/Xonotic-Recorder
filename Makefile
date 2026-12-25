# Xonotic movement recorder: Linux helper targets.
#
# Clone DarkPlaces next to this folder (or point DARKPLACES at your
# checkout), then run `make install` and `make build`.
# Targets:
#   install    copy the recorder overlay into the DarkPlaces checkout
#   build      install, then build the SDL client (make sdl-release)
#   compress   gzip-compress recordings (extra flags via ARGS)

DARKPLACES ?= ../darkplaces
PYTHON ?= python3
ARGS ?=

.PHONY: help install build compress

help:
	@echo "make install   copy the recorder overlay into $(DARKPLACES)"
	@echo "make build     install, then build the SDL client (sdl-release)"
	@echo "make compress  compress recordings (flags via ARGS, for example ARGS='--dir path')"

install:
	cp darkplaces/cl_main.c $(DARKPLACES)/cl_main.c
	cp darkplaces/gl_rmain.c $(DARKPLACES)/gl_rmain.c
	cp darkplaces/makefile.inc $(DARKPLACES)/makefile.inc
	cp darkplaces/mods.c $(DARKPLACES)/mods.c
	cp darkplaces/mods.h $(DARKPLACES)/mods.h
	mkdir -p $(DARKPLACES)/bot
	cp darkplaces/bot/cl_rec.c $(DARKPLACES)/bot/cl_rec.c
	cp darkplaces/bot/cl_rec.h $(DARKPLACES)/bot/cl_rec.h
	cp darkplaces/bot/cl_reclog.c $(DARKPLACES)/bot/cl_reclog.c
	cp darkplaces/bot/cl_reclog.h $(DARKPLACES)/bot/cl_reclog.h
	cp darkplaces/bot/cl_scan.c $(DARKPLACES)/bot/cl_scan.c
	cp darkplaces/bot/cl_scan.h $(DARKPLACES)/bot/cl_scan.h

build: install
	$(MAKE) -C $(DARKPLACES) sdl-release

compress:
	$(PYTHON) compress.py $(ARGS)
