CXX = x86_64-w64-mingw32-g++
WINDRES = x86_64-w64-mingw32-windres
CXXFLAGS = -std=c++17 -O2 -municode -mwindows -static -finput-charset=UTF-8
LIBS = -luser32 -lshell32 -ladvapi32
TARGET = AltWinIME.exe
SRCS = main.cpp
RES = app.rc
RESOBJ = app_res.o

.PHONY: all clean

all: $(TARGET)

$(RESOBJ): $(RES) icon.ico
	$(WINDRES) $(RES) -O coff -o $(RESOBJ)

$(TARGET): $(SRCS) $(RESOBJ)
	$(CXX) $(CXXFLAGS) -o $@ $(SRCS) $(RESOBJ) $(LIBS)

clean:
	rm -f $(TARGET) $(RESOBJ)
