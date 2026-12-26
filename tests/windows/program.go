// A Go program: goroutines, recovered faults, overlapped sockets, deadlines and child processes.
package main

import (
	"fmt"
	"io"
	"net"
	"os"
	"os/exec"
	"sync"
	"time"
)

func check(ok bool, what string) {
	if !ok {
		fmt.Println("FAIL", what)
		os.Exit(1)
	}
}

func main() {
	if len(os.Args) > 1 {
		fmt.Print("child ", os.Args[1])
		os.Exit(3)
	}
	var wg sync.WaitGroup
	var mu sync.Mutex
	total := 0
	for i := 0; i < 200; i++ {
		wg.Add(1)
		go func() { defer wg.Done(); mu.Lock(); total += i; mu.Unlock() }()
	}
	wg.Wait()
	check(total == 19900, "goroutines")
	func() {
		defer func() { check(recover() != nil, "recover") }()
		var p *int
		*p = 1
	}()
	l, err := net.Listen("tcp", "127.0.0.1:0")
	check(err == nil, "listen")
	go func() {
		for {
			s, err := l.Accept()
			if err != nil {
				return
			}
			go func() { b := make([]byte, 64); n, _ := s.Read(b); s.Write(b[:n]); s.Close() }()
		}
	}()
	c, err := net.Dial("tcp", l.Addr().String())
	check(err == nil, "dial")
	c.Write([]byte("ping"))
	b, err := io.ReadAll(c)
	check(err == nil && string(b) == "ping", "echo")
	c, _ = net.Dial("tcp", l.Addr().String())
	c.SetReadDeadline(time.Now().Add(50 * time.Millisecond))
	_, err = c.Read(b)
	check(os.IsTimeout(err), "deadline")
	self, _ := os.Executable()
	out, err := exec.Command(self, "a b").Output()
	check(string(out) == "child a b" && err != nil && err.Error() == "exit status 3", "child: "+string(out)+fmt.Sprint(err))
	fmt.Println("all checks passed")
}
