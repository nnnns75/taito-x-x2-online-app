package main

import (
	"bytes"
	"io"
	"net"
	"testing"
	"time"
)

func udp(t *testing.T) *net.UDPConn {
	t.Helper()
	c, err := net.ListenUDP("udp", &net.UDPAddr{IP: net.IPv4(127, 0, 0, 1)})
	if err != nil {
		t.Fatal(err)
	}
	t.Cleanup(func() { c.Close() })
	return c
}

func recv(t *testing.T, c *net.UDPConn) ([]byte, net.Addr) {
	t.Helper()
	buf := make([]byte, 2048)
	c.SetReadDeadline(time.Now().Add(2 * time.Second))
	n, from, err := c.ReadFrom(buf)
	if err != nil {
		t.Fatalf("rien reçu : %v", err)
	}
	return buf[:n], from
}

func TestRelayUDPAllerRetour(t *testing.T) {
	game, local, remote, peer := udp(t), udp(t), udp(t), udp(t)
	go RelayUDP(local, remote, func() net.Addr { return peer.LocalAddr() }, game.LocalAddr().(*net.UDPAddr))

	game.WriteTo([]byte("entrées J1"), local.LocalAddr())
	got, _ := recv(t, peer)
	if !bytes.Equal(got, []byte("entrées J1")) {
		t.Fatalf("le pair a reçu %q", got)
	}
	peer.WriteTo([]byte("entrées J2"), remote.LocalAddr())
	got, from := recv(t, game)
	if !bytes.Equal(got, []byte("entrées J2")) {
		t.Fatalf("le jeu a reçu %q", got)
	}
	if from.String() != local.LocalAddr().String() {
		t.Fatalf("source vue par le jeu %v, attendu %v (son X2NET_PEER)", from, local.LocalAddr())
	}
}

func TestRelayUDPSansPairJete(t *testing.T) {
	game, local, remote, stranger := udp(t), udp(t), udp(t), udp(t)
	go RelayUDP(local, remote, func() net.Addr { return nil }, game.LocalAddr().(*net.UDPAddr))
	game.WriteTo([]byte("x"), local.LocalAddr())
	stranger.WriteTo([]byte("intrus"), remote.LocalAddr())
	game.SetReadDeadline(time.Now().Add(300 * time.Millisecond))
	if _, _, err := game.ReadFrom(make([]byte, 64)); err == nil {
		t.Fatal("un paquet d'un inconnu est arrivé au jeu")
	}
}

func TestRelayUDPInconnuJete(t *testing.T) {
	game, local, remote, peer, stranger := udp(t), udp(t), udp(t), udp(t), udp(t)
	go RelayUDP(local, remote, func() net.Addr { return peer.LocalAddr() }, game.LocalAddr().(*net.UDPAddr))
	stranger.WriteTo([]byte("intrus"), remote.LocalAddr())
	peer.WriteTo([]byte("ok"), remote.LocalAddr())
	got, _ := recv(t, game)
	if string(got) != "ok" {
		t.Fatalf("le jeu a reçu %q en premier", got)
	}
}

func TestRelayTCP(t *testing.T) {
	back, _ := net.Listen("tcp", "127.0.0.1:0")
	defer back.Close()
	go func() {
		c, err := back.Accept()
		if err == nil {
			io.Copy(c, c) // écho
			c.Close()
		}
	}()
	front, _ := net.Listen("tcp", "127.0.0.1:0")
	defer front.Close()
	go RelayTCP(front, func() (net.Conn, error) { return net.Dial("tcp", back.Addr().String()) })
	c, err := net.Dial("tcp", front.Addr().String())
	if err != nil {
		t.Fatal(err)
	}
	c.Write([]byte("bonjour"))
	buf := make([]byte, 7)
	c.SetReadDeadline(time.Now().Add(2 * time.Second))
	if _, err := io.ReadFull(c, buf); err != nil || string(buf) != "bonjour" {
		t.Fatalf("écho %q, %v", buf, err)
	}
	c.Close()
}

func TestRelayUDPSpectateur(t *testing.T) {
	game, local, remote, peer, watcher := udp(t), udp(t), udp(t), udp(t), udp(t)
	go RelayUDP(local, remote, func() net.Addr { return peer.LocalAddr() }, game.LocalAddr().(*net.UDPAddr))
	req := []byte("X2NP\x06\x03\x01\x00demande")
	watcher.WriteTo(req, remote.LocalAddr())
	got, from := recv(t, game)
	if !bytes.Equal(got, req) {
		t.Fatalf("le jeu a reçu %q", got)
	}
	if from.String() == local.LocalAddr().String() {
		t.Fatal("le spectateur arrive par l'adresse du pair")
	}
	game.WriteTo([]byte("images"), from) // réponse du jeu à ce spectateur
	got, src := recv(t, watcher)
	if !bytes.Equal(got, []byte("images")) || src.String() != remote.LocalAddr().String() {
		t.Fatalf("le spectateur a reçu %q de %v", got, src)
	}
	// un autre paquet d'un inconnu (pas un spectateur) reste jeté
	watcher.WriteTo([]byte("X2NP\x02\x02\x01\x00entrées"), remote.LocalAddr())
	game.SetReadDeadline(time.Now().Add(300 * time.Millisecond))
	if _, _, err := game.ReadFrom(make([]byte, 64)); err == nil {
		t.Fatal("un paquet de joueur d'un inconnu est arrivé au jeu")
	}
}

// OutRun 2 à 4 : l'hôte n'a pas de pair unique ; chaque invité (paquets « OR2N ») a sa voie jusqu'au jeu.
func TestRelayUDPInvitesOutRun(t *testing.T) {
	game, local, remote, a, b := udp(t), udp(t), udp(t), udp(t), udp(t)
	go RelayUDP(local, remote, func() net.Addr { return nil }, game.LocalAddr().(*net.UDPAddr))
	a.WriteTo([]byte("OR2N-invite-a"), remote.LocalAddr())
	got, fromA := recv(t, game)
	if string(got) != "OR2N-invite-a" {
		t.Fatalf("le jeu a reçu %q", got)
	}
	b.WriteTo([]byte("OR2N-invite-b"), remote.LocalAddr())
	_, fromB := recv(t, game)
	if fromA.String() == fromB.String() {
		t.Fatal("le jeu ne distingue pas les deux invités")
	}
	game.WriteTo([]byte("pour a"), fromA)
	game.WriteTo([]byte("pour b"), fromB)
	if got, _ := recv(t, a); string(got) != "pour a" {
		t.Fatalf("a a reçu %q", got)
	}
	if got, _ := recv(t, b); string(got) != "pour b" {
		t.Fatalf("b a reçu %q", got)
	}
}
