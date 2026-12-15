package main

import (
	"fmt"
	"go/ast"
	"go/parser"
	"go/token"
	"strconv"
	"strings"
)

type Direction int

const (
	ToServer Direction = iota
	ToClient
	Both
)

func (d Direction) cppName() string {
	switch d {
	case ToServer:
		return "Direction::ToServer"
	case ToClient:
		return "Direction::ToClient"
	case Both:
		return "Direction::Both"
	default:
		return "Direction::ToServer"
	}
}

type Frame struct {
	GoName    string
	Wire      string
	Direction Direction
}

type ParsedFile struct {
	ProtocolVersion int
	Frames          []Frame
}

func directionFromDirective(group *ast.CommentGroup) (Direction, bool) {
	if group == nil {
		return 0, false
	}
	for _, c := range group.List {
		switch c.Text {
		case "//haoma:dir to-server":
			return ToServer, true
		case "//haoma:dir to-client":
			return ToClient, true
		case "//haoma:dir both":
			return Both, true
		}
	}
	return 0, false
}

func ParseFrameGo(path string) (*ParsedFile, error) {
	fset := token.NewFileSet()
	astFile, err := parser.ParseFile(fset, path, nil, parser.ParseComments)
	if err != nil {
		return nil, fmt.Errorf("framegen: parse %s: %w", path, err)
	}

	result := &ParsedFile{}
	sawProtocolVersion := false

	for _, decl := range astFile.Decls {
		genDecl, ok := decl.(*ast.GenDecl)
		if !ok || genDecl.Tok != token.CONST {
			continue
		}

		prevType := ""
		for _, spec := range genDecl.Specs {
			valueSpec, ok := spec.(*ast.ValueSpec)
			if !ok {
				continue
			}

			isRepeat := valueSpec.Type == nil && len(valueSpec.Values) == 0
			if isRepeat {
				if prevType == "FrameType" {
					names := make([]string, len(valueSpec.Names))
					for i, n := range valueSpec.Names {
						names[i] = n.Name
					}
					return nil, fmt.Errorf("framegen: %s repeats the FrameType spec above it with no wire string of its own, in %s", strings.Join(names, ", "), path)
				}
				continue
			}

			if typeIdent, ok := valueSpec.Type.(*ast.Ident); ok {
				prevType = typeIdent.Name
			} else {
				prevType = ""
			}

			if prevType != "FrameType" {

				if len(valueSpec.Names) != 1 {
					continue
				}
				name := valueSpec.Names[0].Name
				if name != "ProtocolVersion" {
					continue
				}
				if len(valueSpec.Values) != 1 {
					return nil, fmt.Errorf("framegen: ProtocolVersion has %d values, want 1, in %s", len(valueSpec.Values), path)
				}
				lit, ok := valueSpec.Values[0].(*ast.BasicLit)
				if !ok || lit.Kind != token.INT {
					return nil, fmt.Errorf("framegen: ProtocolVersion is not an int literal in %s", path)
				}
				v, err := strconv.Atoi(lit.Value)
				if err != nil {
					return nil, fmt.Errorf("framegen: ProtocolVersion value %q in %s: %w", lit.Value, path, err)
				}
				result.ProtocolVersion = v
				sawProtocolVersion = true
				continue
			}

			if len(valueSpec.Names) != 1 || len(valueSpec.Values) != 1 {
				names := make([]string, len(valueSpec.Names))
				for i, n := range valueSpec.Names {
					names[i] = n.Name
				}
				return nil, fmt.Errorf("framegen: a FrameType spec (%s) has %d names and %d values, want 1 and 1, in %s", strings.Join(names, ", "), len(valueSpec.Names), len(valueSpec.Values), path)
			}
			name := valueSpec.Names[0].Name

			lit, ok := valueSpec.Values[0].(*ast.BasicLit)
			if !ok || lit.Kind != token.STRING {
				return nil, fmt.Errorf("framegen: %s is a FrameType with a non-string value in %s", name, path)
			}
			wire, err := strconv.Unquote(lit.Value)
			if err != nil {
				return nil, fmt.Errorf("framegen: %s wire value %q in %s: %w", name, lit.Value, path, err)
			}

			direction, ok := directionFromDirective(valueSpec.Comment)
			if !ok {
				return nil, fmt.Errorf("framegen: %s (wire %q) has no //haoma:dir directive", name, wire)
			}

			result.Frames = append(result.Frames, Frame{
				GoName:    name,
				Wire:      wire,
				Direction: direction,
			})
		}
	}

	if !sawProtocolVersion {
		return nil, fmt.Errorf("framegen: no ProtocolVersion constant found in %s", path)
	}

	return result, nil
}
