// x2-tailnet : nœud Tailscale intégré à Type X Recomp (lancé par le launcher).
//
//	lobby  : TCP 127.0.0.1:8765 → <--lobby> à travers Tailscale
//	parties: jeu → UDP 127.0.0.1:7201 → <pair>:7200 ; Tailscale :7200 → jeu 127.0.0.1:7200
//	contrôle: http://127.0.0.1:8764/status (GET), /peer (POST {"ip":"100.x.y.z"} ; "" = aucun)
//
// S'arrête quand son entrée standard se ferme (le launcher est parti).
package main

import (
	"context"
	"encoding/json"
	"flag"
	"fmt"
	"io"
	"log"
	"net"
	"net/http"
	"net/netip"
	"os"
	"sync"
	"time"

	"tailscale.com/tsnet"
)

// authKey : secret de client OAuth, injecté à la compilation (-ldflags "-X main.authKey=…").
var authKey string

type state struct {
	mu    sync.Mutex
	State string `json:"state"`
	IP    string `json:"ip"`
	Error string `json:"error"`
	peer  net.Addr
}

func (s *state) set(st, ip, e string) { s.mu.Lock(); s.State, s.IP, s.Error = st, ip, e; s.mu.Unlock() }
func (s *state) getPeer() net.Addr    { s.mu.Lock(); defer s.mu.Unlock(); return s.peer }

func main() {
	dir := flag.String("state", "", "dossier d'état (requis)")
	host := flag.String("hostname", "x2-joueur", "nom de cet appareil dans Tailscale")
	lobby := flag.String("lobby", "x2-lobby:8765", "adresse du lobby dans Tailscale")
	flag.Parse()
	if *dir == "" || authKey == "" {
		fmt.Fprintln(os.Stderr, "x2-tailnet : --state manquant ou programme compilé sans clé")
		os.Exit(2)
	}
	st := &state{State: "starting"}
	ctl, err := net.Listen("tcp", "127.0.0.1:8764")
	if err != nil {
		log.Fatalf("x2-tailnet : port de contrôle 8764 occupé (%v)", err)
	}
	go control(ctl, st)
	go func() { io.Copy(io.Discard, os.Stdin); os.Exit(0) }()

	srv := &tsnet.Server{
		Hostname:      *host,
		Dir:           *dir,
		ClientSecret:  authKey + "?ephemeral=true&preauthorized=true",
		Ephemeral:     true,
		AdvertiseTags: []string{"tag:x2player"},
		Logf:          func(string, ...any) {},
	}
	for {
		ctx, cancel := context.WithTimeout(context.Background(), 60*time.Second)
		_, err = srv.Up(ctx)
		cancel()
		if err == nil {
			break
		}
		st.set("error", "", "Tailscale : "+err.Error())
		log.Printf("x2-tailnet : %v (nouvel essai dans 15 s)", err)
		time.Sleep(15 * time.Second)
	}
	ip4, _ := srv.TailscaleIPs()
	st.set("running", ip4.String(), "")
	log.Printf("x2-tailnet : connecté, %s", ip4)

	lob, err := net.Listen("tcp", "127.0.0.1:8765")
	if err != nil {
		st.set("error", ip4.String(), "port 8765 occupé")
		select {}
	}
	go RelayTCP(lob, func() (net.Conn, error) {
		ctx, cancel := context.WithTimeout(context.Background(), 10*time.Second)
		defer cancel()
		return srv.Dial(ctx, "tcp", *lobby)
	})
	local, err := net.ListenPacket("udp", "127.0.0.1:7201")
	if err != nil {
		st.set("error", ip4.String(), "port 7201 occupé")
		select {}
	}
	remote, err := srv.ListenPacket("udp", netip.AddrPortFrom(ip4, 7200).String())
	if err != nil {
		st.set("error", ip4.String(), "UDP Tailscale : "+err.Error())
		select {}
	}
	RelayUDP(local, remote, st.getPeer, &net.UDPAddr{IP: net.IPv4(127, 0, 0, 1), Port: 7200})
}

func control(l net.Listener, st *state) {
	mux := http.NewServeMux()
	mux.HandleFunc("GET /status", func(w http.ResponseWriter, r *http.Request) {
		st.mu.Lock()
		defer st.mu.Unlock()
		w.Header().Set("content-type", "application/json")
		json.NewEncoder(w).Encode(st)
	})
	mux.HandleFunc("POST /peer", func(w http.ResponseWriter, r *http.Request) {
		var b struct{ IP string `json:"ip"` }
		if json.NewDecoder(io.LimitReader(r.Body, 256)).Decode(&b) != nil {
			http.Error(w, "json", http.StatusBadRequest)
			return
		}
		var p net.Addr
		if b.IP != "" {
			a, err := netip.ParseAddr(b.IP)
			if err != nil {
				http.Error(w, "ip", http.StatusBadRequest)
				return
			}
			p = net.UDPAddrFromAddrPort(netip.AddrPortFrom(a, 7200))
		}
		st.mu.Lock()
		st.peer = p
		st.mu.Unlock()
		w.WriteHeader(http.StatusNoContent)
	})
	http.Serve(l, mux)
}
