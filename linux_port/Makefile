CXX = g++
CXXFLAGS = -std=c++17 -O2 -Wall -Wextra -pthread -MMD -MP $(shell pkg-config --cflags gtkmm-3.0)
LDFLAGS = -pthread $(shell pkg-config --libs gtkmm-3.0)
TARGET = roguex

SRC_DIR = src
OBJ_DIR = obj
BIN = $(TARGET)

SOURCES = $(wildcard $(SRC_DIR)/*.cpp)
OBJECTS = $(patsubst $(SRC_DIR)/%.cpp, $(OBJ_DIR)/%.o, $(SOURCES))
DEPS = $(OBJECTS:.o=.d)

all: $(BIN)

$(BIN): $(OBJECTS)
	$(CXX) $(OBJECTS) -o $@ $(LDFLAGS)

$(OBJ_DIR)/%.o: $(SRC_DIR)/%.cpp | $(OBJ_DIR)
	$(CXX) $(CXXFLAGS) -c $< -o $@

$(OBJ_DIR):
	mkdir -p $(OBJ_DIR)

clean:
	rm -rf $(OBJ_DIR) $(BIN)

-include $(DEPS)

.PHONY: all clean
