all: build

C_SOURCES = src/term.c \
		    src/commands.c \
		    src/files.c \
		    src/simple_comms.c \
			src/dltsh.c \
		    src/editor.c \

DLTSH_BINARIES_DIR = /usr/bin/dltsh-bin/

build: src/term.c src/commands.c src/files.c src/dltsh.c src/simple_comms.c
	clang $(C_SOURCES) -o ./bin/dltsh
	clang++ src/help_table.cpp -o ./bin/table -lncursesw
	clang++ src/manual.cpp -o bin/manual -lncursesw 
	rustc src/dexide.rs -o ./bin/dexide
	rustc src/calc.rs   -o ./bin/calc
	rustc src/clocks.rs -o ./bin/clocks

run:
	./bin/dltsh

clean:
	@sudo rm -rf $(DLTSH_BINARIES_DIR)
	@sudo rm -f /usr/bin/dltsh

install:
	@echo "Building dltsh from source code"
	@mkdir -p bin/
	@make build

	@echo "Installing dltsh binaries"
	@sudo mkdir -p $(DLTSH_BINARIES_DIR)
	@sudo cp -r bin/dltsh /usr/bin/
	@sudo cp -r bin/calc $(DLTSH_BINARIES_DIR)
	@sudo cp -r bin/dexide $(DLTSH_BINARIES_DIR)
	@sudo cp -r bin/clocks $(DLTSH_BINARIES_DIR)
	@sudo cp -r bin/table $(DLTSH_BINARIES_DIR)
	@sudo cp -r bin/manual $(DLTSH_BINARIES_DIR)

.PHONY: build run clean all
