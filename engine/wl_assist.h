// Footprint, unopened-door and secret-wall overlays -- see wl_assist.cpp.
#ifndef __WL_ASSIST_H_
#define __WL_ASSIST_H_

#ifdef __EMSCRIPTEN__
void assist_marks_reset(void);
void assist_marks_record(void);
void assist_marks_tick(unsigned elapsed);
void assist_marks_begin_frame(void);
void assist_marks_door_column(int column, int door, int u);
void assist_marks_wall_column(int column, int tx, int ty, int u);
void assist_marks_draw(byte *vbuf, unsigned pitch);
void assist_door_visited(int door);
#endif

#endif
