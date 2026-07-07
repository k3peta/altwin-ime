CXX = x86_64-w64-mingw32-g++
CXXFLAGS = -std=c++17 -O2 -municode -mwindows -static -finput-charset=UTF-8
LIBS = -luser32 -lshell32 -ladvapi32
TARGET = AltWinIME.exe
SRCS = main.cpp

.PHONY: all clean

all: $(TARGET)

$(TARGET): $(SRCS)
	$(CXX) $(CXXFLAGS) -o $@ $^ $(LIBS)

clean:
	rm -f $(TARGET)
