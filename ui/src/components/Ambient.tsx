import React from 'react';

/** Minimalist pure-black / pure-white backdrop floor (no colored blobs or rainbow noise). */
export const Ambient: React.FC = () => (
  <div className="ambient" aria-hidden>
    <div className="ambient__veil" />
  </div>
);
