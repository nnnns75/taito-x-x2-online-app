package main

import (
	"io"
	"net"
)

// RelayUDP relaie les paquets du jeu : ce que le jeu envoie à `local` part vers le pair par `remote` ;
// ce que le pair envoie à `remote` est renvoyé au jeu depuis `local` (le jeu le voit venir de son
// X2NET_PEER). Sans pair, ou venant d'une autre adresse que le pair, les paquets sont jetés.
func RelayUDP(local, remote net.PacketConn, peer func() net.Addr, game *net.UDPAddr) error {
	errc := make(chan error, 2)
	go func() {
		buf := make([]byte, 2048)
		for {
			n, _, err := local.ReadFrom(buf)
			if err != nil {
				errc <- err
				return
			}
			if p := peer(); p != nil {
				remote.WriteTo(buf[:n], p)
			}
		}
	}()
	go func() {
		buf := make([]byte, 2048)
		for {
			n, from, err := remote.ReadFrom(buf)
			if err != nil {
				errc <- err
				return
			}
			if p := peer(); p != nil && from.String() == p.String() {
				local.WriteTo(buf[:n], game)
			}
		}
	}()
	return <-errc
}

// RelayTCP accepte les connexions de `l` et relie chacune à une connexion ouverte par `dial`.
func RelayTCP(l net.Listener, dial func() (net.Conn, error)) error {
	for {
		c, err := l.Accept()
		if err != nil {
			return err
		}
		go func() {
			defer c.Close()
			d, err := dial()
			if err != nil {
				return
			}
			defer d.Close()
			done := make(chan struct{}, 2)
			go func() { io.Copy(d, c); done <- struct{}{} }()
			go func() { io.Copy(c, d); done <- struct{}{} }()
			<-done
		}()
	}
}
