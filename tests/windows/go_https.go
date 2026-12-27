// Offline HTTPS proof: exercise Go's Windows verifier with a temporary CA,
// including a negative hostname check. Never install anything on the host.
package main

import (
	"crypto/tls"
	"crypto/x509"
	"fmt"
	"io"
	"net"
	"os"
	"strings"
	"syscall"
	"time"
)

func main() {
	pool, err := x509.SystemCertPool()
	if err != nil || pool == nil {
		panic("system pool")
	}
	name, _ := syscall.UTF16PtrFromString("ROOT")
	store, err := syscall.CertOpenSystemStore(0, name)
	if err != nil {
		panic(err)
	}
	defer syscall.CertCloseStore(store, 0)
	root, err := syscall.CertEnumCertificatesInStore(store, nil)
	if err != nil {
		panic(err)
	}
	syscall.CertFreeCertificateContext(root)
	ca, err := os.ReadFile("ca.der")
	if err != nil {
		panic(err)
	}
	ctx, err := syscall.CertCreateCertificateContext(1, &ca[0], uint32(len(ca)))
	if err != nil {
		panic(err)
	}
	defer syscall.CertFreeCertificateContext(ctx)
	der, err := os.ReadFile("server.der")
	if err != nil {
		panic(err)
	}
	leaf, err := x509.ParseCertificate(der)
	if err != nil {
		panic(err)
	}
	opts := x509.VerifyOptions{Roots: pool, DNSName: "localhost"}
	if _, err = leaf.Verify(opts); err == nil {
		panic("unexpected trust")
	}
	if err = syscall.CertAddCertificateContextToStore(store, ctx, 4, nil); err != nil {
		panic(err)
	}
	chains, err := leaf.Verify(opts)
	if err != nil {
		panic(err)
	}
	if len(chains) == 0 || len(chains[0]) != 2 {
		panic("incomplete chain")
	}
	opts.DNSName = "wrong.invalid"
	if _, err = leaf.Verify(opts); err == nil {
		panic("hostname accepted")
	}
	port, err := os.ReadFile("go.port")
	if err != nil {
		panic(err)
	}
	client, err := tls.DialWithDialer(&net.Dialer{Timeout: 10 * time.Second}, "tcp", "127.0.0.1:"+strings.TrimSpace(string(port)), &tls.Config{ServerName: "localhost", RootCAs: pool})
	if err != nil {
		panic(err)
	}
	defer client.Close()
	if len(client.ConnectionState().VerifiedChains) == 0 {
		panic("no verified chain")
	}
	if _, err = io.WriteString(client, "GET / HTTP/1.0\r\nHost: localhost\r\n\r\n"); err != nil {
		panic(err)
	}
	response := make([]byte, 12)
	if _, err = io.ReadFull(client, response); err != nil || string(response) != "HTTP/1.0 200" {
		panic("HTTPS response")
	}
	fmt.Println("system pool, TLS server policy and HTTPS passed")
}
