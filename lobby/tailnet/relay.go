package main

import (
	"io"
	"net"
	"sync"
	"time"
)

// RelayUDP relaie les paquets du jeu : ce que le jeu envoie à `local` part vers le pair par `remote` ;
// ce que le pair envoie à `remote` est renvoyé au jeu depuis `local` (le jeu le voit venir de son
// X2NET_PEER). Venant d'une autre adresse que le pair, seuls passent les paquets de spectateurs
// (voir spectators) ; le reste est jeté.
func RelayUDP(local, remote net.PacketConn, peer func() net.Addr, game *net.UDPAddr) error {
	errc := make(chan error, 2)
	specs := newSpectators(remote, game)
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
			} else if isSpectatorPacket(buf[:n]) || isOutRunPacket(buf[:n]) {
				specs.forward(from, buf[:n])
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

// Spectateurs (x2-utf8fix.c, X2NET_MODE=watch) : un autre joueur du tailnet peut suivre le match de
// l'hôte. Ses paquets (en-tête « X2NP », côté 3) arrivent sur `remote` d'une adresse qui n'est pas le
// pair ; chacun reçoit sa propre socket locale, d'où ses paquets partent vers le jeu, pour que le jeu
// le distingue des autres et lui réponde : ce que le jeu envoie à cette socket repart vers lui.
const (
	maxSpectators = 8
	spectatorIdle = 30 * time.Second
)

func isSpectatorPacket(b []byte) bool {
	return len(b) >= 8 && b[0] == 'X' && b[1] == '2' && b[2] == 'N' && b[3] == 'P' && b[5] == 3
}

// Invités d'une course OutRun 2 (or2net.c, en-tête « OR2N ») : l'hôte en a jusqu'à trois, et les reçoit
// comme des spectateurs, chacun par sa propre socket locale.
func isOutRunPacket(b []byte) bool {
	return len(b) >= 4 && string(b[:4]) == "OR2N"
}

type spectator struct {
	conn net.PacketConn
	last time.Time
}

type spectators struct {
	mu     sync.Mutex
	remote net.PacketConn
	game   *net.UDPAddr
	byAddr map[string]*spectator
}

func newSpectators(remote net.PacketConn, game *net.UDPAddr) *spectators {
	return &spectators{remote: remote, game: game, byAddr: map[string]*spectator{}}
}

func (s *spectators) forward(from net.Addr, b []byte) {
	s.mu.Lock()
	now := time.Now()
	for k, v := range s.byAddr { // les spectateurs partis
		if now.Sub(v.last) > spectatorIdle {
			v.conn.Close()
			delete(s.byAddr, k)
		}
	}
	sp := s.byAddr[from.String()]
	if sp == nil {
		if len(s.byAddr) >= maxSpectators {
			s.mu.Unlock()
			return
		}
		c, err := net.ListenPacket("udp", "127.0.0.1:0")
		if err != nil {
			s.mu.Unlock()
			return
		}
		sp = &spectator{conn: c}
		s.byAddr[from.String()] = sp
		go s.back(c, from)
	}
	sp.last = now
	s.mu.Unlock()
	sp.conn.WriteTo(b, s.game)
}

// back renvoie au spectateur ce que le jeu lui répond, jusqu'à la fermeture de sa socket.
func (s *spectators) back(c net.PacketConn, to net.Addr) {
	buf := make([]byte, 2048)
	for {
		n, _, err := c.ReadFrom(buf)
		if err != nil {
			return
		}
		s.remote.WriteTo(buf[:n], to)
	}
}
