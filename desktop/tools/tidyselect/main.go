package main

import (
	"flag"
	"fmt"
	"os"
)

func main() {
	deps := flag.String("deps", "", "the build's .ninja_deps")
	since := flag.String("since", "", "the stamp file of the last tidy that passed")
	flag.Parse()

	if *deps == "" || *since == "" {
		fmt.Fprintln(os.Stderr, "tidyselect: -deps and -since are required")
		os.Exit(1)
	}
	stamp, err := os.Stat(*since)
	if err != nil {
		fmt.Fprintf(os.Stderr, "tidyselect: %v\n", err)
		os.Exit(1)
	}
	selected, err := Select(*deps, stamp.ModTime(), flag.Args())
	if err != nil {
		fmt.Fprintf(os.Stderr, "tidyselect: %v\n", err)
		os.Exit(1)
	}
	for _, source := range selected {
		fmt.Println(source)
	}
}
