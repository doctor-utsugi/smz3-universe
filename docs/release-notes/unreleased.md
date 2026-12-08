Changes on main since v0.18.5, for the next release's notes. Not built or tested together yet.

### Browser

- Co-op: the other players are drawn in the world again (only the mini-map showed them). The browser's clock reached
  the co-op channel stuck at its largest value, so poses were never sent on time, and on an https page the channel
  asked for ws:// where only wss:// is allowed.
